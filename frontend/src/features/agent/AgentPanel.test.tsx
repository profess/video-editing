import { act, screen, waitFor, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'

import { useDisplayedSourceSync, useEditorStore, useEditProject } from '@/features/editor/model'
import { op, type Job, type ProjectDocument } from '@/shared/api/types'
import { asset, project, projectResponse, s } from '@/test/builders'
import { renderWithProviders } from '@/test/render'
import { API, apiError, job, server } from '@/test/server'

import { AgentPanel } from './AgentPanel'
import { DRAFTING_MESSAGE } from './AgentTurn'

const A1 = asset('a1', s(15))
const SAVED = project().clip('c1', A1).build().doc
/** What every proposal here does: trim c1 to its first 10 s. */
const AFTER = project()
  .clip('c1', A1, { src: [0, s(10)] })
  .build().doc
const WAIT = { timeout: 4000 }
const noop = () => {}

// --- scenario DSL -------------------------------------------------------------------------

type JobState = () => Job

interface AgentBackend {
  /** Bodies of POST /projects/{id}/agent, in order. */
  requests: Record<string, unknown>[]
  /** Job ids of POST /jobs/{id}/apply, in order. */
  applies: string[]
  /** Base versions of POST /operations, in order. */
  commits: number[]
  /** Script the next job ids: j1, j2, … */
  jobs: Map<string, JobState>
  version: () => number
  setVersion: (version: number) => void
  /** Answer the next Apply calls with this instead of applying. */
  applyResponse: ((jobId: string) => Response | Promise<Response>) | null
  /** Delay or fail POST /operations. */
  operationsResponse: (() => Response | Promise<Response>) | null
}

/** A project at version 2 (c1, 0-15 s) with an agent endpoint, scripted jobs, Apply and edits. */
function agentBackend(): AgentBackend {
  let version = 2
  let document: ProjectDocument = SAVED
  let next = 1
  const b: AgentBackend = {
    requests: [],
    applies: [],
    commits: [],
    jobs: new Map(),
    version: () => version,
    setVersion: (v) => {
      version = v
    },
    applyResponse: null,
    operationsResponse: null,
  }
  server.use(
    http.get(`${API}/projects/:id`, () => HttpResponse.json(projectResponse(document, version))),
    http.get(`${API}/projects/:id/assets`, () => HttpResponse.json([A1])),
    http.get(`${API}/projects/:id/history`, () => HttpResponse.json([])),
    http.post(`${API}/projects/:id/agent`, async ({ request }) => {
      b.requests.push((await request.json()) as Record<string, unknown>)
      return HttpResponse.json({ job_id: `j${next++}` }, { status: 202 })
    }),
    http.get(`${API}/jobs/:id`, ({ params }) => {
      const state = b.jobs.get(params.id as string)
      return state ? HttpResponse.json(state()) : apiError(404, 'job_not_found', 'no job')
    }),
    http.post(`${API}/jobs/:id/apply`, async ({ params }) => {
      const id = params.id as string
      b.applies.push(id)
      if (b.applyResponse) return b.applyResponse(id)
      version += 1
      document = AFTER
      const applied = version
      const before = b.jobs.get(id)!
      b.jobs.set(id, () => withAppliedVersion(before(), applied))
      return HttpResponse.json({ applied_version: applied })
    }),
    http.post(`${API}/projects/:id/operations`, async ({ request }) => {
      const body = (await request.json()) as { base_version: number }
      b.commits.push(body.base_version)
      if (b.operationsResponse) {
        const response = await b.operationsResponse()
        if (!response.ok) return response
      }
      if (body.base_version !== version) {
        return apiError(409, 'version_conflict', 'changed', { current_version: version })
      }
      version += 1
      return HttpResponse.json({ version, document, results: [] })
    }),
    http.post(`${API}/projects/:id/undo`, () => {
      version += 1
      document = SAVED
      return HttpResponse.json({ version, document })
    }),
  )
  return b
}

function withAppliedVersion(state: Job, applied: number): Job {
  return { ...state, result: { ...(state.result as object), applied_version: applied } as Job['result'] }
}

const running =
  (id: string): JobState =>
  () =>
    job({ id, status: 'running' })
const failed =
  (id: string, code = 'llm_error'): JobState =>
  () =>
    job({ id, status: 'failed', error: { code, message: 'x' } })
const applied =
  (id: string, version: number, reply = 'Trimmed the first 5 seconds.'): JobState =>
  () =>
    job({
      id,
      status: 'succeeded',
      result: {
        kind: 'applied',
        reply,
        version,
        llm_calls: 1,
        looked_at: [],
        operations: [
          { op: 'trim_clip', params: { clip_id: 'c1', source_in_ms: 5000, ripple: true }, created_ids: [] },
        ],
      },
    })
function proposal(
  id: string,
  { base = 2, reply = `1. Trim c1 (${id}).`, format = 1, empty = false } = {},
): JobState {
  return () =>
    job({
      id,
      status: 'succeeded',
      result: {
        kind: 'proposal',
        reply,
        llm_calls: 1,
        looked_at: [],
        applied_version: null,
        proposal: empty
          ? null
          : {
              format,
              base_version: base,
              operations: [
                { op: 'trim_clip', params: { clip_id: 'c1', source_out_ms: 10000 }, created_ids: [] },
              ],
              document_before: SAVED,
              document_after: AFTER,
            },
      },
    })
}
/** A job that runs until `release()`, then becomes `then`. */
function gated(id: string, then: JobState): { state: JobState; release: () => void } {
  let done = false
  return { state: () => (done ? then() : running(id)()), release: () => (done = true) }
}

/** A manual edit button (an ordinary `commit()`), to interleave edits with Apply. */
function ManualEdit() {
  const { commit } = useEditProject('p1')
  return (
    <button type="button" onClick={() => void commit([op('delete_clip', { clip_id: 'c1', ripple: false })])}>
      Manual edit
    </button>
  )
}

function Editor() {
  useDisplayedSourceSync('p1')
  return (
    <>
      <ManualEdit />
      <AgentPanel projectId="p1" />
    </>
  )
}

async function renderPanel() {
  const rendered = renderWithProviders(<Editor />)
  await screen.findByRole('textbox', { name: 'Agent request' })
  return rendered
}

const box = () => screen.getByRole('textbox', { name: 'Agent request' })
const button = (name: string | RegExp) => screen.getByRole('button', { name })
const reviewCard = () => screen.findByRole('region', { name: 'Proposal review' }, WAIT)
const store = () => useEditorStore.getState()

async function type(text: string) {
  await userEvent.clear(box())
  await userEvent.type(box(), text)
}

async function sendNormal(text: string) {
  await type(text)
  await userEvent.click(button('Send'))
}

async function propose(text: string) {
  if (!screen.queryByRole('button', { name: 'Propose' }))
    await userEvent.click(screen.getByRole('radio', { name: /Plan/ }))
  await type(text)
  await userEvent.click(button('Propose'))
}

beforeEach(() => localStorage.clear())

// --- Normal mode (unchanged behavior) ------------------------------------------------------

it('sends the prompt with the current version and shows the result with one-click undo', async () => {
  const b = agentBackend()
  const gate = gated('j1', applied('j1', 2))
  b.jobs.set('j1', gate.state)
  await renderPanel()
  await sendNormal('Trim the first 5 seconds')
  expect(await screen.findByText(/Agent is working/)).toBeInTheDocument()
  gate.release()

  expect(await screen.findByText('Trimmed the first 5 seconds.', {}, WAIT)).toBeInTheDocument()
  expect(screen.getByText('Trimmed a clip (in 0:05), ripple')).toBeInTheDocument()
  expect(b.requests).toEqual([{ base_version: 2, prompt: 'Trim the first 5 seconds', mode: 'apply' }])
  expect(button(/Undo agent edit/)).toBeEnabled()
})

it.each([
  ['version_conflict', /edited while the agent was working/],
  ['timeout', /took too long/],
  ['llm_error', /could not be reached/],
  ['proposal_too_large', /too large to review/],
])('explains a %s failure and offers a retry', async (code, message) => {
  const b = agentBackend()
  b.jobs.set('j1', failed('j1', code))
  await renderPanel()
  await sendNormal('Do something')
  expect(await screen.findByText(message, {}, WAIT)).toBeInTheDocument()
  expect(button(/Retry/)).toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Undo agent edit/ })).not.toBeInTheDocument()
})

it('marks a turn as undone once its edit group is undone (BUG-001)', async () => {
  const b = agentBackend()
  b.jobs.set('j1', applied('j1', 2, 'Cut out the blue section.'))
  let isApplied = true
  server.use(
    http.get(`${API}/projects/:id/history`, () =>
      HttpResponse.json([
        {
          seq: 1,
          actor: 'agent',
          agent_job_id: 'j1',
          operations: [],
          created_at: '2026-11-11T00:00:00',
          applied: isApplied,
        },
      ]),
    ),
    http.post(`${API}/projects/:id/undo`, () => {
      isApplied = false
      return HttpResponse.json({ version: 3, document: SAVED })
    }),
  )
  await renderPanel()
  await sendNormal('Cut the blue part')
  await screen.findByText('Cut out the blue section.', {}, WAIT)
  expect(screen.queryByText('Undone')).not.toBeInTheDocument()

  await userEvent.click(button(/Undo agent edit/))
  expect(await screen.findByText('Undone')).toBeInTheDocument()
  expect(screen.getByText(/no longer on the timeline/)).toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Undo agent edit/ })).not.toBeInTheDocument()
})

// --- Mode switch (§2.1) -------------------------------------------------------------------

it('Shift+Tab in the request box cycles Normal → Plan → Normal and is remembered', async () => {
  agentBackend()
  await renderPanel()
  expect(screen.getByRole('radio', { name: 'Normal' })).toBeChecked()
  box().focus()

  await userEvent.keyboard('{Shift>}{Tab}{/Shift}')
  expect(screen.getByRole('radio', { name: /Plan/ })).toBeChecked()
  expect(box()).toHaveFocus()
  expect(button('Propose')).toBeInTheDocument()
  expect(screen.getByText('Plan mode: changes are proposed for review')).toBeInTheDocument()
  expect(localStorage.getItem('agentMode')).toBe('plan')

  await userEvent.keyboard('{Shift>}{Tab}{/Shift}')
  expect(screen.getByRole('radio', { name: 'Normal' })).toBeChecked()
  expect(screen.getByText('Normal mode: changes are applied right away')).toBeInTheDocument()
  expect(localStorage.getItem('agentMode')).toBe('normal')
})

it('Shift+Tab elsewhere keeps moving focus and does not switch', async () => {
  agentBackend()
  await renderPanel()
  screen.getByRole('radio', { name: 'Normal' }).focus()
  await userEvent.keyboard('{Shift>}{Tab}{/Shift}')
  expect(screen.getByRole('radio', { name: 'Normal' })).toBeChecked()
})

it.each([
  ['plan', 'Plan'],
  ['normal', 'Normal'],
  ['bogus', 'Normal'],
])('restores the stored mode %s as %s', async (stored, shown) => {
  localStorage.setItem('agentMode', stored)
  agentBackend()
  await renderPanel()
  expect(screen.getByRole('radio', { name: new RegExp(shown) })).toBeChecked()
})

// --- Plan jobs ----------------------------------------------------------------------------

it('a Plan job drafts without soft-locking the timeline and blocks a second request', async () => {
  const b = agentBackend()
  const gate = gated('j1', proposal('j1'))
  b.jobs.set('j1', gate.state)
  await renderPanel()
  await propose('Cut the silences')

  expect(await screen.findByText(DRAFTING_MESSAGE)).toBeInTheDocument()
  expect(b.requests).toEqual([{ base_version: 2, prompt: 'Cut the silences', mode: 'propose' }])
  expect(store().agentJobActive).toBe(true)
  expect(store().agentRunning).toBe(false)
  await type('Another one')
  expect(button('Propose')).toBeDisabled()

  gate.release()
  await reviewCard()
  expect(store().agentJobActive).toBe(false)
  expect(button('Propose')).toBeEnabled()
})

it('Retry keeps the submitted mode, not the current toggle', async () => {
  const b = agentBackend()
  b.jobs.set('j1', failed('j1'))
  b.jobs.set('j2', proposal('j2'))
  await renderPanel()
  await propose('Cut the silences')
  await screen.findByText(/could not be reached/, {}, WAIT)
  await userEvent.click(screen.getByRole('radio', { name: 'Normal' }))
  await userEvent.click(button(/Retry/))
  await waitFor(() => expect(b.requests).toHaveLength(2))
  expect(b.requests[1]).toEqual({ base_version: 2, prompt: 'Cut the silences', mode: 'propose' })
})

it('a no-edit proposal shows only the reply', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1', { reply: 'Crossfades are not supported.', empty: true }))
  await renderPanel()
  await propose('Add a crossfade')
  expect(await screen.findByText('Crossfades are not supported.', {}, WAIT)).toBeInTheDocument()
  expect(screen.queryByRole('region', { name: 'Proposal review' })).not.toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Review/ })).not.toBeInTheDocument()
})

it('a proposal of an unknown format can’t be reviewed and offers Re-run', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1', { format: 7, reply: 'Old reply.' }))
  await renderPanel()
  await propose('Cut it')
  expect(await screen.findByText('This proposal can’t be reviewed.', {}, WAIT)).toBeInTheDocument()
  expect(screen.getByText('Old reply.')).toBeInTheDocument()
  expect(screen.queryByRole('region', { name: 'Proposal review' })).not.toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Review/ })).not.toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Undo/ })).not.toBeInTheDocument()
  expect(button(/Re-run/)).toBeEnabled()
})

// --- Review card --------------------------------------------------------------------------

it('opens the review in Current view, with the changes and no Undo', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()

  expect(store().openReviewJobId).toBe('j1')
  expect(store().reviewView).toBe('current')
  expect(within(card).getByRole('radio', { name: 'Current' })).toBeChecked()
  expect(within(card).getByRole('list', { name: 'Changes' })).toHaveTextContent(
    /Changed.*clip a1\.mp4 · Main \(video\)/,
  )
  // Versions match (2 = base), yet an unapplied proposal never offers Undo.
  expect(screen.queryByRole('button', { name: /Undo agent edit/ })).not.toBeInTheDocument()
  expect(within(card).getByRole('button', { name: /Apply/ })).toBeEnabled()
})

it('Normal requests are disabled in Proposed view while Plan requests still work', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  b.jobs.set('j2', proposal('j2'))
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('radio', { name: 'Proposed' }))
  expect(store().reviewView).toBe('proposed')

  await userEvent.click(screen.getByRole('radio', { name: 'Normal' }))
  await type('Trim more')
  expect(button('Send')).toBeDisabled()
  expect(screen.getByText('Switch to Current to send a Normal request.')).toBeInTheDocument()
  await userEvent.keyboard('{Meta>}{Enter}{/Meta}{Control>}{Enter}{/Control}')
  expect(b.requests).toHaveLength(1)

  await userEvent.click(screen.getByRole('radio', { name: /Plan/ }))
  await userEvent.click(button('Propose'))
  await waitFor(() => expect(b.requests).toHaveLength(2))
  expect(b.requests[1]?.mode).toBe('propose')
})

it('Apply works in Proposed view, refreshes the project, closes the review, and offers Undo', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('radio', { name: 'Proposed' }))
  act(() => store().setPlayhead(s(12)))

  await userEvent.click(within(card).getByRole('button', { name: /Apply/ }))

  await waitFor(() => expect(store().openReviewJobId).toBeNull())
  expect(b.applies).toEqual(['j1'])
  expect(store().reviewView).toBe('current')
  expect(store().reviewOwnerJobId).toBeNull()
  expect(store().playheadMs).toBe(s(10)) // clamped to the new saved document
  expect(await screen.findByText('Applied')).toBeInTheDocument()
  expect(button(/Undo agent edit/)).toBeEnabled()
})

it('marks the review Out of date when the project changes, and offers Re-run', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  b.jobs.set('j2', proposal('j2', { base: 3 }))
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('radio', { name: 'Current' }))
  await userEvent.click(button('Manual edit'))

  expect(await within(card).findByText('Out of date')).toBeInTheDocument()
  expect(store().reviewView).toBe('current')
  expect(within(card).getByRole('button', { name: /Apply/ })).toBeDisabled()
  expect(within(card).getByRole('radio', { name: 'Proposed' })).toBeDisabled()
  expect(within(card).getByRole('list', { name: 'Changes' })).toBeInTheDocument()
  expect(within(card).getByRole('button', { name: /Revise/ })).toBeEnabled()

  await userEvent.click(within(card).getByRole('button', { name: /Re-run/ }))
  await waitFor(() => expect(b.requests).toHaveLength(2))
  expect(b.requests[1]).toEqual({ base_version: 3, prompt: 'Trim it', mode: 'propose' })
  await waitFor(() => expect(store().openReviewJobId).toBe('j2'), WAIT)
})

it('an Apply answered with version_conflict turns the review Out of date', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  b.applyResponse = () => {
    b.setVersion(3)
    return apiError(409, 'version_conflict', 'changed', { current_version: 3 })
  }
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('button', { name: /Apply/ }))
  expect(await within(card).findByText('Out of date')).toBeInTheDocument()
})

it.each([['proposal_unsupported'], ['proposal_replay_failed']])(
  'an Apply answered with %s can’t be applied and offers Re-run',
  async (code) => {
    const b = agentBackend()
    b.jobs.set('j1', proposal('j1'))
    b.applyResponse = () => apiError(409, code, 'no')
    await renderPanel()
    await propose('Trim it')
    const card = await reviewCard()
    await userEvent.click(within(card).getByRole('button', { name: /Apply/ }))
    expect(await within(card).findByText('This proposal can’t be applied.')).toBeInTheDocument()
    expect(within(card).getByRole('button', { name: /Apply/ })).toBeDisabled()
    expect(within(card).getByRole('button', { name: /Re-run/ })).toBeEnabled()
  },
)

it.each([
  ['succeeds', true, 'out of date'],
  ['fails', false, 'applied'],
])('Apply queued behind a pending manual edit that %s', async (_, editSucceeds, outcome) => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  let finishEdit: () => void = noop
  b.operationsResponse = () =>
    new Promise<Response>((resolve) => {
      finishEdit = () =>
        resolve(editSucceeds ? new Response(null, { status: 200 }) : apiError(422, 'operation_invalid', 'no'))
    })
  b.applyResponse = null
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()

  await userEvent.click(button('Manual edit'))
  await waitFor(() => expect(b.commits).toEqual([2]))
  await userEvent.click(within(card).getByRole('button', { name: /Apply/ }))
  await new Promise((resolve) => setTimeout(resolve, 50))
  expect(b.applies).toEqual([]) // queued in the same mutation scope
  b.applyResponse = editSucceeds
    ? () => apiError(409, 'version_conflict', 'changed', { current_version: 3 })
    : null
  finishEdit()

  await waitFor(() => expect(b.applies).toEqual(['j1']))
  if (outcome === 'out of date') {
    expect(await within(card).findByText('Out of date')).toBeInTheDocument()
  } else {
    await waitFor(() => expect(store().openReviewJobId).toBeNull())
    expect(await screen.findByText('Applied')).toBeInTheDocument()
  }
})

it('a lost Apply response is detected when the review turns Out of date', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  b.applyResponse = () => {
    // The server applied it, but the response never arrives.
    b.setVersion(3)
    b.jobs.set('j1', () => withAppliedVersion(proposal('j1')(), 3))
    return HttpResponse.error()
  }
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('button', { name: /Apply/ }))
  await waitFor(() => expect(store().openReviewJobId).toBeNull(), WAIT)
  expect(await screen.findByText('Applied')).toBeInTheDocument()
  expect(screen.queryByText('Out of date')).not.toBeInTheDocument()
})

// --- Ownership (P9-k) ---------------------------------------------------------------------

it('a new Plan request keeps the open review applyable until it replaces it', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  const second = gated('j2', proposal('j2', { base: 3 }))
  b.jobs.set('j2', second.state)
  await renderPanel()
  await propose('Trim it')
  let card = await reviewCard()
  await propose('Trim it differently')
  await screen.findByText(DRAFTING_MESSAGE)
  expect(store().reviewOwnerJobId).toBe('j2')

  // The old review stays open and usable, Apply included.
  await userEvent.click(within(card).getByRole('button', { name: /Apply/ }))
  await waitFor(() => expect(store().openReviewJobId).toBeNull())
  expect(store().reviewOwnerJobId).toBe('j2') // Apply only clears its own ownership

  second.release()
  await waitFor(() => expect(store().openReviewJobId).toBe('j2'), WAIT)
  card = await reviewCard()
  expect(within(card).getByText('1. Trim c1 (j2).')).toBeInTheDocument()
})

it('a new proposal replacing the review in Proposed view keeps the view, pauses and clamps', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  const second = gated('j2', proposal('j2'))
  b.jobs.set('j2', second.state)
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('radio', { name: 'Proposed' }))
  await propose('Trim it again')
  act(() => {
    store().setPlayhead(s(14)) // beyond the proposed document's 10 s
    store().setPlaying(true)
  })
  second.release()
  await waitFor(() => expect(store().openReviewJobId).toBe('j2'), WAIT)
  expect(store().reviewView).toBe('proposed')
  await waitFor(() => expect(store().playing).toBe(false))
  expect(store().playheadMs).toBe(s(10))
})

it('Discard while a request typed in the box runs keeps it as the owner', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  const second = gated('j2', proposal('j2'))
  b.jobs.set('j2', second.state)
  await renderPanel()
  await propose('Trim it')
  const card = await reviewCard()
  await propose('Something else')
  await userEvent.click(within(card).getByRole('button', { name: /Discard/ }))
  expect(store().openReviewJobId).toBeNull()
  expect(store().reviewOwnerJobId).toBe('j2')
  second.release()
  await waitFor(() => expect(store().openReviewJobId).toBe('j2'), WAIT)
})

it('Revise sends the feedback; Apply and Revise wait for it; Discard drops it, and it lands with Review', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  const revision = gated('j2', proposal('j2'))
  b.jobs.set('j2', revision.state)
  await renderPanel()
  await propose('Cut the silences')
  const card = await reviewCard()

  await userEvent.click(within(card).getByRole('button', { name: /Revise/ }))
  await userEvent.type(
    within(card).getByRole('textbox', { name: 'Revision feedback' }),
    'keep the long pause',
  )
  await userEvent.keyboard('{Meta>}{Enter}{/Meta}')
  await waitFor(() => expect(b.requests).toHaveLength(2))
  expect(b.requests[1]).toEqual({
    base_version: 2,
    prompt: 'keep the long pause',
    mode: 'propose',
    revise: { previous_job_id: 'j1' },
  })
  expect(await screen.findByText('keep the long pause')).toBeInTheDocument() // the user message
  await waitFor(() => expect(within(card).getByRole('button', { name: /Apply/ })).toBeDisabled())
  expect(within(card).getByRole('button', { name: /Revise/ })).toBeDisabled()
  expect(within(card).getByRole('button', { name: /Discard/ })).toBeEnabled()

  await userEvent.click(within(card).getByRole('button', { name: /Discard/ }))
  expect(store().reviewOwnerJobId).toBeNull()
  revision.release()
  // Lands as an ordinary turn with a Review button; the discarded one has one too.
  await waitFor(() => expect(screen.getAllByRole('button', { name: /Review/ })).toHaveLength(2), WAIT)
  expect(store().openReviewJobId).toBeNull()

  await userEvent.click(screen.getAllByRole('button', { name: /Review/ })[1]!)
  expect(store().openReviewJobId).toBe('j2')
  expect(store().reviewOwnerJobId).toBe('j2')
})

it('a failed revision leaves the previous review open and usable', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  b.jobs.set('j2', failed('j2'))
  await renderPanel()
  await propose('Cut the silences')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('button', { name: /Revise/ }))
  await userEvent.type(within(card).getByRole('textbox', { name: 'Revision feedback' }), 'less')
  await userEvent.click(within(card).getByRole('button', { name: 'Send' }))
  await screen.findByText(/could not be reached/, {}, WAIT)
  expect(store().openReviewJobId).toBe('j1')
  expect(within(card).getByRole('button', { name: /Apply/ })).toBeEnabled()
})

it('Re-run of a revision of an applied proposal explains revise_not_allowed', async () => {
  const b = agentBackend()
  b.jobs.set('j1', proposal('j1'))
  b.jobs.set('j2', failed('j2'))
  await renderPanel()
  await propose('Cut the silences')
  const card = await reviewCard()
  await userEvent.click(within(card).getByRole('button', { name: /Revise/ }))
  await userEvent.type(within(card).getByRole('textbox', { name: 'Revision feedback' }), 'less')
  await userEvent.click(within(card).getByRole('button', { name: 'Send' }))
  await screen.findByText(/could not be reached/, {}, WAIT)
  server.use(http.post(`${API}/projects/:id/agent`, () => apiError(422, 'revise_not_allowed', 'no')))
  await userEvent.click(button(/Retry/))
  expect(
    await screen.findByText('The earlier proposal was applied; send a new request instead.'),
  ).toBeInTheDocument()
})
