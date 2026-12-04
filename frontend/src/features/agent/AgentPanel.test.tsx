import { screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'

import type { Job } from '@/shared/api/types'
import { asset, project, s } from '@/test/builders'
import { renderWithProviders } from '@/test/render'
import { API, fakeBackend, job, server } from '@/test/server'

import { AgentPanel } from './AgentPanel'

/** Serve the agent endpoint and a job that reports `states` on successive polls. */
function agentBackend(states: Job[], finalVersion = 1) {
  const { doc, assets } = project()
    .clip('c1', asset('a1', s(15)))
    .build()
  const backend = fakeBackend(doc, assets, { version: finalVersion })
  const requests: unknown[] = []
  let poll = 0
  server.use(
    http.post(`${API}/projects/:id/agent`, async ({ request }) => {
      requests.push(await request.json())
      return HttpResponse.json({ job_id: 'j1' }, { status: 202 })
    }),
    http.get(`${API}/jobs/j1`, () => HttpResponse.json(states[Math.min(poll++, states.length - 1)])),
    http.post(`${API}/projects/:id/undo`, () =>
      HttpResponse.json({ version: finalVersion + 1, document: backend.project().document }),
    ),
  )
  return { requests }
}

async function send(prompt: string) {
  await userEvent.type(screen.getByRole('textbox', { name: 'Agent request' }), prompt)
  await userEvent.click(screen.getByRole('button', { name: 'Send' }))
}

it('sends the prompt with the current version and shows the result with one-click undo', async () => {
  const { requests } = agentBackend(
    [
      job({ id: 'j1', status: 'running' }),
      job({
        id: 'j1',
        status: 'succeeded',
        result: {
          reply: 'Trimmed the first 5 seconds.',
          version: 2,
          operations: [
            { op: 'trim_clip', params: { clip_id: 'c1', source_in_ms: 5000, ripple: true }, created_ids: [] },
          ],
        },
      }),
    ],
    2,
  )
  renderWithProviders(<AgentPanel projectId="p1" />)
  await screen.findByRole('textbox', { name: 'Agent request' })
  await send('Trim the first 5 seconds')

  expect(await screen.findByText('Trimmed the first 5 seconds.', {}, { timeout: 4000 })).toBeInTheDocument()
  expect(screen.getByText('Trimmed a clip (in 0:05), ripple')).toBeInTheDocument()
  expect(requests).toEqual([{ base_version: 2, prompt: 'Trim the first 5 seconds' }])
  expect(screen.getByRole('button', { name: /Undo agent edit/ })).toBeEnabled()
})

it.each([
  ['version_conflict', /edited while the agent was working/],
  ['timeout', /took too long/],
  ['llm_error', /could not be reached/],
])('explains a %s failure and offers a retry', async (code, message) => {
  agentBackend([job({ id: 'j1', status: 'failed', error: { code, message: 'x' } })])
  renderWithProviders(<AgentPanel projectId="p1" />)
  await screen.findByRole('textbox', { name: 'Agent request' })
  await send('Do something')
  expect(await screen.findByText(message)).toBeInTheDocument()
  expect(screen.getByRole('button', { name: /Retry/ })).toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Undo agent edit/ })).not.toBeInTheDocument()
})

it('marks a turn as undone once its edit group is undone (BUG-001)', async () => {
  agentBackend(
    [
      job({
        id: 'j1',
        status: 'succeeded',
        result: {
          reply: 'Cut out the blue section.',
          version: 2,
          operations: [{ op: 'delete_clip', params: { clip_id: 'c1', ripple: true }, created_ids: [] }],
        },
      }),
    ],
    2,
  )
  let applied = true
  server.use(
    http.get(`${API}/projects/:id/history`, () =>
      HttpResponse.json([
        {
          seq: 1,
          actor: 'agent',
          agent_job_id: 'j1',
          operations: [],
          created_at: '2026-11-11T00:00:00',
          applied,
        },
      ]),
    ),
    http.post(`${API}/projects/:id/undo`, () => {
      applied = false
      return HttpResponse.json({
        version: 3,
        document: project()
          .clip('c1', asset('a1', s(15)))
          .build().doc,
      })
    }),
  )
  renderWithProviders(<AgentPanel projectId="p1" />)
  await screen.findByRole('textbox', { name: 'Agent request' })
  await send('Cut the blue part')
  await screen.findByText('Cut out the blue section.', {}, { timeout: 4000 })
  expect(screen.queryByText('Undone')).not.toBeInTheDocument()

  await userEvent.click(screen.getByRole('button', { name: /Undo agent edit/ }))
  expect(await screen.findByText('Undone')).toBeInTheDocument()
  expect(screen.getByText(/no longer on the timeline/)).toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Undo agent edit/ })).not.toBeInTheDocument()
})
