import { screen, waitFor, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'

import type { Asset } from '@/shared/api/types'
import { asset, audioAsset, project, s } from '@/test/builders'
import { renderWithProviders } from '@/test/render'
import { API, fakeBackend, server } from '@/test/server'

import { LibraryPanel } from './LibraryPanel'

const READY = { silences: 'ready', transcript: 'ready', shots: 'ready', captions: 'ready' } as const

function setup(assets: Asset[]) {
  const { doc } = project().build()
  fakeBackend(doc, assets)
  renderWithProviders(<LibraryPanel projectId="p1" />)
}

const row = (filename: string) => screen.findByLabelText(`Asset ${filename}`)

it.each([
  ['Indexed', READY],
  ['Indexing…', { ...READY, captions: 'running' }],
  ['Index failed', { ...READY, transcript: 'failed' }],
] as const)('shows "%s" for the footage index', async (label, analysis) => {
  setup([asset('a1', s(10), { analysis })])
  expect(within(await row('a1.mp4')).getByText(label)).toBeInTheDocument()
})

it('lists every layer in the badge label', async () => {
  setup([asset('a1', s(10), { analysis: { ...READY, transcript: 'running', silences: 'skipped' } })])
  expect(
    within(await row('a1.mp4')).getByLabelText(
      'Footage index: Silences: skipped · Transcript: indexing · Shots: ready · Captions: ready',
    ),
  ).toBeInTheDocument()
})

it('retries a failed index and refreshes the library', async () => {
  let analysis: Asset['analysis'] = { ...READY, transcript: 'failed' }
  const retried: string[] = []
  setup([])
  server.use(
    http.get(`${API}/projects/:id/assets`, () => HttpResponse.json([asset('a1', s(10), { analysis })])),
    http.post(`${API}/assets/:id/analyze`, ({ params }) => {
      retried.push(String(params.id))
      analysis = READY
      return HttpResponse.json({ job_id: 'j1' }, { status: 202 })
    }),
  )
  await userEvent.click(await screen.findByRole('button', { name: 'Retry indexing a1.mp4' }))
  await waitFor(() => expect(retried).toEqual(['a1']))
  expect(await within(await row('a1.mp4')).findByText('Indexed')).toBeInTheDocument()
  expect(screen.queryByRole('button', { name: 'Retry indexing a1.mp4' })).not.toBeInTheDocument()
})

it.each([
  [
    'a video',
    asset('v1', s(10), { width: 1280, height: 720, fps: 30 }),
    'v1.mp4',
    'Video',
    '0:10 · 1280×720 · 30 fps',
  ],
  ['an audio-only file', audioAsset('m1', s(10)), 'm1.m4a', 'Audio only', '0:10 · audio only'],
])('lists %s with its icon and facts', async (_, item, filename, icon, facts) => {
  setup([item])
  const assetRow = await row(filename)
  expect(within(assetRow).getByRole('img', { name: icon })).toBeInTheDocument()
  expect(within(assetRow).getByText(facts, { exact: false })).toBeInTheDocument()
})
