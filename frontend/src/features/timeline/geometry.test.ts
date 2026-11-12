import { op, videoClips, type Operation } from '@/shared/api/types'
import { asset, project, s } from '@/test/builders'

import {
  clipDrag,
  msToPx,
  pxToMs,
  snapBlock,
  snapTargets,
  textDrag,
  tickStep,
  type SnapContext,
} from './geometry'

const A1 = asset('a1', s(15))
const A2 = asset('a2', s(20))
const A3 = asset('a3', s(10))

/** c1 0-15s, c2 15-35s, c3 35-45s */
const threeClips = () => project().clip('c1', A1).clip('c2', A2).clip('c3', A3).build().doc

const ctx = (overrides: Partial<SnapContext> = {}): SnapContext => ({
  fps: 60,
  pxPerSecond: 100, // 8 px snap threshold = 80 ms
  targets: [],
  ...overrides,
})
const noMods = { insert: false, ripple: false }
const clip = (doc: ReturnType<typeof threeClips>, id: string) => videoClips(doc).find((c) => c.id === id)!

describe('conversions and ticks', () => {
  it('converts between ms and px', () => {
    expect(msToPx(1500, 40)).toBe(60)
    expect(pxToMs(60, 40)).toBe(1500)
  })

  it.each([
    [400, 250],
    [100, 1000],
    [40, 2000],
    [5, 15000],
  ])('at %i px/s labels every %i ms', (pxPerSecond, step) => {
    expect(tickStep(pxPerSecond)).toBe(step)
  })
})

describe('snapping', () => {
  it('collects edges of other items, 0, and the playhead', () => {
    const doc = project()
      .clip('c1', A3)
      .text('t1', 'x', { at: s(2), dur: s(1) })
      .build().doc
    expect(snapTargets(doc, 4321, 'c1')).toEqual([0, 2000, 3000, 4321])
  })

  it.each([
    ['start snaps to a nearby target', 14_950, [15_000], 15_000],
    ['end snaps when it is the closer edge', 16_960, [27_000], 17_000],
    ['far from targets snaps to a frame', 5_009, [15_000], 5_017],
  ])('%s', (_, start, targets, expected) => {
    expect(snapBlock(start, start < 10_000 ? s(3) : s(10), ctx({ targets }))).toBe(expected)
  })
})

interface DragCase {
  name: string
  id: string
  kind: 'move' | 'trim-start' | 'trim-end'
  delta: number
  modifiers?: { insert: boolean; ripple: boolean }
  expected: Operation[]
}

describe('clipDrag commits the right operation group', () => {
  const cases: DragCase[] = [
    {
      name: 'move into free space',
      id: 'c3',
      kind: 'move',
      delta: s(5),
      expected: [op('move_clip', { clip_id: 'c3', timeline_start_ms: s(40) })],
    },
    {
      name: 'move never goes below zero',
      id: 'c1',
      kind: 'move',
      delta: -s(3),
      expected: [],
    },
    {
      name: 'insert-move the last clip to the start',
      id: 'c3',
      kind: 'move',
      delta: -s(34),
      modifiers: { insert: true, ripple: false },
      expected: [op('move_clip', { clip_id: 'c3', timeline_start_ms: 0, insert: true })],
    },
    {
      name: 'insert-move forwards accounts for lifting the clip',
      id: 'c1',
      kind: 'move',
      delta: s(34), // dropped at c2's end (35s); after lifting c1 (15s) that is 20s
      modifiers: { insert: true, ripple: false },
      expected: [op('move_clip', { clip_id: 'c1', timeline_start_ms: s(20), insert: true })],
    },
    {
      name: 'trim the end shorter',
      id: 'c2',
      kind: 'trim-end',
      delta: -s(5),
      expected: [op('trim_clip', { clip_id: 'c2', source_out_ms: s(15), ripple: false })],
    },
    {
      name: 'trim the end with ripple',
      id: 'c2',
      kind: 'trim-end',
      delta: -s(5),
      modifiers: { insert: false, ripple: true },
      expected: [op('trim_clip', { clip_id: 'c2', source_out_ms: s(15), ripple: true })],
    },
    {
      name: 'trim the end cannot exceed the source',
      id: 'c3',
      kind: 'trim-end',
      delta: s(30),
      expected: [],
    },
    {
      name: 'head trim shorter: trim, then move right',
      id: 'c2',
      kind: 'trim-start',
      delta: s(2),
      expected: [
        op('trim_clip', { clip_id: 'c2', source_in_ms: s(2) }),
        op('move_clip', { clip_id: 'c2', timeline_start_ms: s(17) }),
      ],
    },
    {
      name: 'head ripple trim keeps the start',
      id: 'c1',
      kind: 'trim-start',
      delta: s(5),
      modifiers: { insert: false, ripple: true },
      expected: [op('trim_clip', { clip_id: 'c1', source_in_ms: s(5), ripple: true })],
    },
  ]

  it.each(cases)('$name', ({ id, kind, delta, modifiers, expected }) => {
    const doc = threeClips()
    const target = clip(doc, id)
    const duration = { c1: s(15), c2: s(20), c3: s(10) }[id]!
    const result = clipDrag(doc, target, duration, kind, delta, modifiers ?? noMods, ctx())
    expect(result.operations).toEqual(expected)
  })

  it('head trim longer moves first, so no step overlaps', () => {
    const doc = project()
      .clip('c1', A1, { src: [s(5), s(15)], at: s(5) })
      .build().doc
    const result = clipDrag(doc, clip(doc, 'c1'), s(15), 'trim-start', -s(2), noMods, ctx())
    expect(result.operations).toEqual([
      op('move_clip', { clip_id: 'c1', timeline_start_ms: s(3) }),
      op('trim_clip', { clip_id: 'c1', source_in_ms: s(3) }),
    ])
    expect(result.preview).toMatchObject({ timeline_start_ms: s(3), source_in_ms: s(3) })
  })
})

describe('textDrag', () => {
  const doc = project()
    .text('t1', 'Intro', { at: s(2), dur: s(3) })
    .build().doc
  const item = doc.tracks[1]!.kind === 'text' ? doc.tracks[1]!.items![0]! : undefined!

  it.each([
    ['move', s(1), op('update_text', { text_id: 't1', timeline_start_ms: s(3) })],
    ['trim-start', s(1), op('update_text', { text_id: 't1', timeline_start_ms: s(3), duration_ms: s(2) })],
    ['trim-end', -s(1), op('update_text', { text_id: 't1', duration_ms: s(2) })],
  ] as const)('%s by %i ms', (kind, delta, expected) => {
    expect(textDrag(item, kind, delta, ctx()).operations).toEqual([expected])
  })
})
