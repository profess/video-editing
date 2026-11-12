import { fireEvent, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'

import { useEditorStore } from '@/features/editor/model'
import { op } from '@/shared/api/types'
import { asset, project, s } from '@/test/builders'
import { expectCommitted, renderWithProviders } from '@/test/render'
import { apiError, fakeBackend } from '@/test/server'

import { Timeline } from './Timeline'

const A1 = asset('a1', s(15))
const A2 = asset('a2', s(20))

function setup(options: Parameters<typeof fakeBackend>[2] = {}) {
  const { doc, assets } = project()
    .clip('c1', A1)
    .clip('c2', A2)
    .text('t1', 'Intro', { at: 0, dur: s(3) })
    .build()
  const backend = fakeBackend(doc, assets, options)
  renderWithProviders(<Timeline projectId="p1" />)
  return backend
}

/** Drag an element horizontally by `dx` pixels (100 px/s zoom => 1 px = 10 ms). */
function drag(element: Element, dx: number, init: PointerEventInit = {}) {
  fireEvent.pointerDown(element, { button: 0, clientX: 500, pointerId: 1, ...init })
  fireEvent.pointerMove(element, { clientX: 500 + dx, pointerId: 1, ...init })
  fireEvent.pointerUp(element, { clientX: 500 + dx, pointerId: 1, ...init })
}

beforeEach(() => useEditorStore.setState({ pxPerSecond: 100, snapping: false }))

it('renders clips with accessible labels', async () => {
  setup()
  expect(await screen.findByRole('button', { name: /Clip a1\.mp4, 0:00 to 0:15/ })).toBeInTheDocument()
  expect(screen.getByRole('button', { name: /Text “Intro”, 0:00 to 0:03/ })).toBeInTheDocument()
})

it('splits the clip under the playhead from the toolbar', async () => {
  const backend = setup()
  await screen.findByRole('button', { name: /Clip a1\.mp4/ })
  useEditorStore.getState().setPlayhead(s(20))
  await userEvent.click(screen.getByRole('button', { name: 'Split at playhead' }))
  await expectCommitted(backend, [op('split_clip', { clip_id: 'c2', at_ms: s(20) })])
  expect(backend.baseVersions).toEqual([1])
})

it('dragging a clip commits one move_clip on release', async () => {
  const backend = setup()
  const clip = await screen.findByRole('button', { name: /Clip a2\.mp4/ })
  drag(clip, 300) // +3 s
  await expectCommitted(backend, [op('move_clip', { clip_id: 'c2', timeline_start_ms: s(18) })])
})

it('a click without movement only selects', async () => {
  const backend = setup()
  const clip = await screen.findByRole('button', { name: /Clip a2\.mp4/ })
  drag(clip, 1)
  expect(useEditorStore.getState().selection).toEqual({ kind: 'clip', id: 'c2' })
  expect(backend.committed).toEqual([])
})

it('deletes the selection with ripple from the toolbar', async () => {
  const backend = setup()
  await screen.findByRole('button', { name: /Clip a1\.mp4/ })
  useEditorStore.getState().select({ kind: 'clip', id: 'c1' })
  await userEvent.click(screen.getByRole('button', { name: 'Ripple delete (close the gap)' }))
  await expectCommitted(backend, [op('delete_clip', { clip_id: 'c1', ripple: true })])
})

it('reports a rejected edit with the server message', async () => {
  setup({ respond: () => apiError(422, 'operation_invalid', 'operation 0 (move_clip) rejected: overlap') })
  const clip = await screen.findByRole('button', { name: /Clip a2\.mp4/ })
  drag(clip, -300)
  expect(await screen.findByText(/rejected: overlap/)).toBeInTheDocument()
  expect(useEditorStore.getState().dragPreview).toBeNull()
})

it('a version conflict reloads the project and explains why', async () => {
  setup({ respond: () => apiError(409, 'version_conflict', 'changed', { current_version: 7 }) })
  const clip = await screen.findByRole('button', { name: /Clip a2\.mp4/ })
  drag(clip, 300)
  expect(await screen.findByText(/changed elsewhere/)).toBeInTheDocument()
})
