import { createEvent, fireEvent, screen, waitFor } from '@testing-library/react'
import userEvent from '@testing-library/user-event'

import { useEditorStore } from '@/features/editor/model'
import { op } from '@/shared/api/types'
import { asset, audioAsset, project, s } from '@/test/builders'
import { expectCommitted, renderWithProviders } from '@/test/render'
import { apiError, fakeBackend } from '@/test/server'

import { ASSET_DRAG_TYPE, Timeline } from './Timeline'

const A1 = asset('a1', s(15))
const A2 = asset('a2', s(20))
const A3 = asset('a3', s(5)) // in the library, not on the timeline

function setup(options: Parameters<typeof fakeBackend>[2] = {}) {
  const { doc, assets } = project()
    .clip('c1', A1)
    .clip('c2', A2)
    .text('t1', 'Intro', { at: 0, dur: s(3) })
    .build()
  const backend = fakeBackend(doc, [...assets, A3], options)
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
  await expectCommitted(backend, [
    op('move_clip', { clip_id: 'c2', timeline_start_ms: s(18), make_room: true }),
  ])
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
  drag(clip, 300)
  expect(await screen.findByText(/rejected: overlap/)).toBeInTheDocument()
  expect(useEditorStore.getState().dragPreview).toBeNull()
})

it('a version conflict reloads the project and explains why', async () => {
  setup({ respond: () => apiError(409, 'version_conflict', 'changed', { current_version: 7 }) })
  const clip = await screen.findByRole('button', { name: /Clip a2\.mp4/ })
  drag(clip, 300)
  expect(await screen.findByText(/changed elsewhere/)).toBeInTheDocument()
})

/** Fire a drag event at `clientX`. jsdom has no DragEvent, so clientX must be set by hand. */
function fireDrag(kind: 'dragOver' | 'drop', target: Element, dataTransfer: object, clientX: number) {
  const event = createEvent[kind](target, { dataTransfer })
  Object.defineProperty(event, 'clientX', { value: clientX })
  fireEvent(target, event)
}

/** Left edge of a clip block in px (100 px/s zoom). */
const leftOf = async (name: RegExp) => parseFloat((await screen.findByRole('button', { name })).style.left)

it('dragging a clip onto another reorders: the other clip slides aside, then make_room is sent', async () => {
  const backend = setup() // c1 0-15 s, c2 15-35 s
  const c2 = await screen.findByRole('button', { name: /Clip a2\.mp4/ })
  fireEvent.pointerDown(c2, { button: 0, clientX: 2000, pointerId: 1 })
  fireEvent.pointerMove(c2, { clientX: 600, pointerId: 1 }) // -14 s: dropped at 1 s, inside c1
  expect(await leftOf(/Clip a1\.mp4/)).toBe(2000) // c1 pushed to 20 s while dragging
  fireEvent.pointerUp(c2, { clientX: 600, pointerId: 1 })
  await expectCommitted(backend, [
    op('move_clip', { clip_id: 'c2', timeline_start_ms: s(1), make_room: true }),
  ])
})

it('dropping a library asset onto a clip previews a ghost and the pushed clips, then adds with make_room', async () => {
  const backend = setup()
  const track = await screen.findByRole('list', { name: 'Video track' })
  useEditorStore.getState().setAssetDrag({ assetId: 'a3', durationMs: s(5) })
  const dataTransfer = { types: [ASSET_DRAG_TYPE], getData: () => 'a3', dropEffect: 'none' }
  const at1s = 176 + 100 // track header + 1 s at 100 px/s

  fireDrag('dragOver', track, dataTransfer, at1s)
  expect(screen.getByTestId('ghost-clip')).toHaveAttribute('data-start-ms', '0') // inserted at c1's start
  expect(await leftOf(/Clip a1\.mp4/)).toBe(500)
  expect(await leftOf(/Clip a2\.mp4/)).toBe(2000)

  fireDrag('drop', track, dataTransfer, at1s)
  expect(screen.queryByTestId('ghost-clip')).not.toBeInTheDocument()
  await expectCommitted(backend, [
    op('add_clip', { asset_id: 'a3', timeline_start_ms: s(1), make_room: true, track_id: 'video' }),
  ])
})

it('dropping an audio-only asset explains that it cannot go on the video track', async () => {
  const music = audioAsset('m1', s(30))
  const { doc } = project().clip('c1', A1).build()
  const rejection = 'operation 0 (add_clip) rejected: this asset is audio only; place it on an audio track'
  fakeBackend(doc, [A1, music], {
    respond: () =>
      apiError(422, 'operation_invalid', rejection, {
        op_index: 0,
        op: 'add_clip',
        rule: 'asset_has_no_video',
        field: 'asset_id',
      }),
  })
  renderWithProviders(<Timeline projectId="p1" />)
  const track = await screen.findByRole('list', { name: 'Video track' })
  useEditorStore.getState().setAssetDrag({ assetId: 'm1', durationMs: s(30) })
  const dataTransfer = { types: [ASSET_DRAG_TYPE], getData: () => 'm1', dropEffect: 'none' }

  fireDrag('drop', track, dataTransfer, 176 + 1600) // after c1 (0-15 s)
  expect(await screen.findByText('Audio-only files can’t go on the video track.')).toBeInTheDocument()
})

// --- scrubbing the playhead (plan 05). c1 0-15 s, c2 15-35 s; 100 px/s; ruler starts at x = 176 ---

const playhead = () => useEditorStore.getState().playheadMs
const rulerX = (seconds: number) => 176 + seconds * 100

it('pressing and dragging on the ruler scrubs continuously, then stops on release', async () => {
  const backend = setup()
  const ruler = await screen.findByLabelText('Timeline ruler')
  fireEvent.pointerDown(ruler, { button: 0, clientX: rulerX(2), pointerId: 1 })
  expect(playhead()).toBe(s(2)) // a press seeks immediately, like a click
  fireEvent.pointerMove(ruler, { clientX: rulerX(5), pointerId: 1 })
  await waitFor(() => expect(playhead()).toBe(s(5))) // updated during the drag
  fireEvent.pointerUp(ruler, { clientX: rulerX(5), pointerId: 1 })
  fireEvent.pointerMove(ruler, { clientX: rulerX(9), pointerId: 1 })
  await new Promise((resolve) => requestAnimationFrame(resolve))
  expect(playhead()).toBe(s(5)) // no longer following after release
  expect(backend.committed).toEqual([])
})

it('grabbing the head follows the pointer from where the playhead is, without jumping', async () => {
  setup()
  useEditorStore.setState({ playheadMs: s(3) })
  const head = await screen.findByRole('slider', { name: 'Playhead' })
  fireEvent.pointerDown(head, { button: 0, clientX: 900, pointerId: 1 }) // anywhere on the head
  fireEvent.pointerMove(head, { clientX: 1000, pointerId: 1 }) // +100 px = +1 s
  fireEvent.pointerUp(head, { clientX: 1000, pointerId: 1 }) // release flushes the last position
  expect(playhead()).toBe(s(4))
})

it('scrubbing pauses playback', async () => {
  setup()
  useEditorStore.setState({ playing: true })
  fireEvent.pointerDown(await screen.findByLabelText('Timeline ruler'), {
    button: 0,
    clientX: rulerX(1),
    pointerId: 1,
  })
  expect(useEditorStore.getState().playing).toBe(false)
})

it.each([
  ['with the magnet on, snaps to a clip edge', true, s(15)],
  ['with the magnet off, lands on the nearest frame', false, 14_967],
])('%s', async (_, snapping, expected) => {
  setup()
  useEditorStore.setState({ snapping })
  const ruler = await screen.findByLabelText('Timeline ruler')
  fireEvent.pointerDown(ruler, { button: 0, clientX: rulerX(14.97), pointerId: 1 }) // 3 px before c2
  fireEvent.pointerUp(ruler, { clientX: rulerX(14.97), pointerId: 1 })
  expect(playhead()).toBe(expected)
})

it('scrubbing stays within the project', async () => {
  setup()
  const ruler = await screen.findByLabelText('Timeline ruler')
  fireEvent.pointerDown(ruler, { button: 0, clientX: rulerX(40), pointerId: 1 }) // past the 35 s end
  fireEvent.pointerUp(ruler, { clientX: rulerX(40), pointerId: 1 })
  expect(playhead()).toBe(s(35))
})

it.each([
  ['→ moves one frame', '{ArrowRight}', s(10) + 17],
  ['← moves one frame', '{ArrowLeft}', s(10) - 17],
  ['Shift+→ moves one second', '{Shift>}{ArrowRight}{/Shift}', s(11)],
  ['Home goes to the start', '{Home}', 0],
  ['End goes to the end', '{End}', s(35)],
])('the head is a keyboard slider: %s', async (_, keys, expected) => {
  setup()
  useEditorStore.setState({ playheadMs: s(10) })
  const head = await screen.findByRole('slider', { name: 'Playhead' })
  head.focus()
  await userEvent.keyboard(keys)
  expect(playhead()).toBe(expected)
  expect(head).toHaveAttribute('aria-valuenow', String(expected))
})
