import { fireEvent, screen, waitFor, within } from '@testing-library/react'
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

const uploadPreflight = http.options(
  `${API}/projects/:id/assets`,
  () =>
    new HttpResponse(null, {
      headers: {
        'access-control-allow-origin': '*',
        'access-control-allow-methods': 'POST',
        'access-control-allow-headers': 'content-type',
      },
    }),
)

it('shows rules and uploads only the accepted file in a mixed drop', async () => {
  const uploaded: string[] = []
  setup([])
  server.use(
    uploadPreflight,
    http.post(`${API}/projects/:id/assets`, async ({ request }) => {
      uploaded.push(await request.text())
      return HttpResponse.json(asset('a1', s(1)), {
        status: 201,
        headers: { 'access-control-allow-origin': '*' },
      })
    }),
  )
  const rules = await screen.findByText('MP4, MOV · up to 2 GB')
  expect(screen.getByLabelText('Upload video files')).toHaveAttribute('accept', 'video/*,audio/*,.mp4,.mov')
  fireEvent.drop(rules, {
    dataTransfer: { types: ['Files'], files: [new File(['a'], 'notes.pdf'), new File(['b'], 'clip.mp4')] },
  })
  expect(
    await screen.findByText("notes.pdf isn't a video or audio file. Accepted: MP4, MOV"),
  ).toBeInTheDocument()
  await waitFor(() => expect(uploaded).toHaveLength(1))
  expect(uploaded[0]).toContain('filename="clip.mp4"')
  expect(uploaded[0]).not.toContain('notes.pdf')
})

it.each(['pending', 'failed'])('keeps uploads available while rules are %s', async (state) => {
  const uploaded: string[] = []
  setup([])
  server.use(
    http.get(`${API}/upload-rules`, () =>
      state === 'failed' ? new HttpResponse(null, { status: 503 }) : new Promise(() => {}),
    ),
    uploadPreflight,
    http.post(`${API}/projects/:id/assets`, async ({ request }) => {
      uploaded.push(await request.text())
      return HttpResponse.json(asset('a1', s(1)), {
        status: 201,
        headers: { 'access-control-allow-origin': '*' },
      })
    }),
  )
  const dropZone = await screen.findByText('Drop video or audio files here or click to upload')
  expect(screen.queryByText('MP4, MOV · up to 2 GB')).not.toBeInTheDocument()
  expect(screen.getByLabelText('Upload video files')).toHaveAttribute('accept', 'video/*,audio/*')
  fireEvent.drop(dropZone, { dataTransfer: { types: ['Files'], files: [new File(['a'], 'notes.pdf')] } })
  await waitFor(() => expect(uploaded).toHaveLength(1))
  expect(uploaded[0]).toContain('filename="notes.pdf"')
})
