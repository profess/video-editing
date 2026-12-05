/**
 * The Proposed view is view-only (plan 09 §4.3, P9-i): commit() and undo/redo send nothing, edit
 * controls are disabled, and the editor shows the proposed document. Every edit path is tried.
 */
import { act, fireEvent, screen, waitFor } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'

import { useDisplayedSourceSync, useEditorStore, VIEW_ONLY_MESSAGE } from '@/features/editor/model'
import { Inspector } from '@/features/inspector'
import { LibraryPanel } from '@/features/library'
import { Timeline } from '@/features/timeline'
import { asset, project, s } from '@/test/builders'
import { renderWithProviders } from '@/test/render'
import { API, fakeBackend, job, server } from '@/test/server'

import { EditorShortcuts } from './EditorPage'

const A1 = asset('a1', s(15))
const A2 = asset('a2', s(5))

function Editor() {
  useDisplayedSourceSync('p1')
  return (
    <>
      <EditorShortcuts projectId="p1" />
      <LibraryPanel projectId="p1" />
      <Timeline projectId="p1" />
      <Inspector projectId="p1" />
    </>
  )
}

/** Saved: c1 (0-15 s) and text t1. Proposed: c1 trimmed to 0-10 s, t1 deleted. */
function setup({ view = 'proposed' as 'current' | 'proposed' } = {}) {
  const saved = project()
    .clip('c1', A1)
    .text('t1', 'Intro', { at: 0, dur: s(3) })
    .build()
  const after = project()
    .clip('c1', A1, { src: [0, s(10)] })
    .build().doc
  const backend = fakeBackend(saved.doc, [A1, A2], { version: 2 })
  const undoRequests: unknown[] = []
  server.use(
    http.get(`${API}/jobs/j1`, () =>
      HttpResponse.json(
        job({
          id: 'j1',
          status: 'succeeded',
          result: {
            kind: 'proposal',
            reply: '1. Trim.',
            llm_calls: 1,
            looked_at: [],
            applied_version: null,
            proposal: {
              format: 1,
              base_version: 2,
              operations: [],
              document_before: saved.doc,
              document_after: after,
            },
          },
        }),
      ),
    ),
    http.post(`${API}/projects/:id/undo`, () => {
      undoRequests.push('undo')
      return HttpResponse.json({ version: 3, document: saved.doc })
    }),
    http.get(`${API}/projects/:id/history`, () =>
      HttpResponse.json([
        {
          seq: 1,
          actor: 'user',
          agent_job_id: null,
          operations: [],
          created_at: '2026-12-05T00:00:00',
          applied: true,
        },
      ]),
    ),
  )
  useEditorStore.setState({
    openReviewJobId: 'j1',
    reviewOwnerJobId: 'j1',
    reviewView: view,
    pxPerSecond: 100,
  })
  renderWithProviders(<Editor />)
  return { backend, undoRequests }
}

it('shows the proposed document, labelled, with edit controls disabled', async () => {
  setup()
  expect(await screen.findByRole('button', { name: /Clip a1\.mp4, 0:00 to 0:10/ })).toBeInTheDocument()
  expect(screen.queryByRole('button', { name: /Text “Intro”/ })).not.toBeInTheDocument()
  expect(screen.getByText('Proposed (not saved)')).toBeInTheDocument()
  for (const name of ['Split at playhead', 'Add text at playhead', 'Delete selection']) {
    expect(screen.getByRole('button', { name })).toBeDisabled()
  }
  expect(await screen.findByRole('button', { name: 'Add a2.mp4 to the timeline' })).toBeDisabled()
})

it('inspects a proposed item read-only, with the proposed values', async () => {
  setup()
  await userEvent.click(await screen.findByRole('button', { name: /Clip a1\.mp4/ }))
  const sourceOut = await screen.findByLabelText('Source out')
  expect(sourceOut).toHaveValue('0:10.000')
  expect(sourceOut).toBeDisabled()
})

it.each([
  [
    'timeline drag',
    async () => {
      const clip = await screen.findByRole('button', { name: /Clip a1\.mp4/ })
      fireEvent.pointerDown(clip, { button: 0, clientX: 500, pointerId: 1 })
      fireEvent.pointerMove(clip, { clientX: 800, pointerId: 1 })
      fireEvent.pointerUp(clip, { clientX: 800, pointerId: 1 })
    },
  ],
  [
    'keyboard split (S)',
    async () => {
      await screen.findByRole('button', { name: /Clip a1\.mp4/ })
      act(() => useEditorStore.getState().setPlayhead(s(5)))
      await userEvent.keyboard('s')
    },
  ],
  [
    'keyboard undo (⌘Z / Ctrl+Z)',
    async () => {
      await screen.findByRole('button', { name: /Clip a1\.mp4/ })
      await userEvent.keyboard('{Control>}z{/Control}{Meta>}z{/Meta}')
    },
  ],
  [
    'library drop on the timeline',
    async () => {
      await screen.findByRole('button', { name: /Clip a1\.mp4/ })
      const track = screen.getByRole('list', { name: 'Video track' })
      fireEvent.drop(track.parentElement!.parentElement!, {
        dataTransfer: { getData: () => 'a2', types: ['application/x-editor-asset'] },
      })
    },
  ],
])('in Proposed view, %s sends nothing', async (_, attempt) => {
  const { backend, undoRequests } = setup()
  await attempt()
  await new Promise((resolve) => setTimeout(resolve, 50))
  expect(backend.committed).toEqual([])
  expect(undoRequests).toEqual([])
})

it('commit() refuses with a toast naming the way back', async () => {
  setup()
  await screen.findByRole('button', { name: /Clip a1\.mp4/ })
  act(() => useEditorStore.getState().setPlayhead(s(5)))
  await userEvent.keyboard('s')
  expect((await screen.findAllByText(VIEW_ONLY_MESSAGE)).length).toBeGreaterThan(0)
})

it('switching Current ↔ Proposed pauses, clamps the playhead, and clears a missing selection', async () => {
  setup({ view: 'current' })
  await screen.findByRole('button', { name: /Text “Intro”/ })
  act(() => {
    useEditorStore.getState().setPlayhead(s(14))
    useEditorStore.getState().select({ kind: 'text', id: 't1' })
    useEditorStore.getState().setPlaying(true)
  })
  act(() => useEditorStore.getState().setReviewView('proposed'))
  await screen.findByRole('button', { name: /Clip a1\.mp4, 0:00 to 0:10/ })
  await waitFor(() => expect(useEditorStore.getState().playheadMs).toBe(s(10)))
  expect(useEditorStore.getState().playing).toBe(false)
  expect(useEditorStore.getState().selection).toBeNull()
})

it('a selection that exists in both documents survives the switch', async () => {
  setup({ view: 'current' })
  await screen.findByRole('button', { name: /Clip a1\.mp4/ })
  act(() => useEditorStore.getState().select({ kind: 'clip', id: 'c1' }))
  act(() => useEditorStore.getState().setReviewView('proposed'))
  await screen.findByRole('button', { name: /Clip a1\.mp4, 0:00 to 0:10/ })
  expect(useEditorStore.getState().selection).toEqual({ kind: 'clip', id: 'c1' })
})
