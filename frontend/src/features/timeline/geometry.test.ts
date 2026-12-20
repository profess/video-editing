import { clipDuration, op, videoClips, type Operation, type VideoClip } from '@/shared/api/types'
import { asset, project, s } from '@/test/builders'

import {
  clipDrag,
  makeRoom,
  scrubTime,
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
const noMods = { ripple: false }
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

describe('scrubTime (plan 05)', () => {
  it.each([
    ['below zero clamps to 0', -500, [], 0],
    ['past the end clamps to the end', 12_000, [], 10_000],
    ['snaps to a nearby clip edge', 4_960, [5_000], 5_000],
    ['far from targets snaps to a frame', 5_009, [9_000], 5_017],
    ['snapping off still snaps to frames (frame 299 at 60 fps)', 4_990, [], 4_983],
  ])('%s', (_, raw, targets, expected) => {
    expect(scrubTime(raw, s(10), ctx({ targets }))).toBe(expected)
  })

  it('leaves the playhead out of the snap targets when it is what moves', () => {
    const doc = project().clip('c1', A3).build().doc
    expect(snapTargets(doc, null)).toEqual([0, 10_000])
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
  modifiers?: { ripple: boolean }
  expected: Operation[]
}

describe('clipDrag commits the right operation group', () => {
  const cases: DragCase[] = [
    {
      name: 'move into free space',
      id: 'c3',
      kind: 'move',
      delta: s(5),
      expected: [op('move_clip', { clip_id: 'c3', timeline_start_ms: s(40), make_room: true })],
    },
    {
      name: 'move never goes below zero',
      id: 'c1',
      kind: 'move',
      delta: -s(3),
      expected: [],
    },
    {
      name: 'move onto another clip sends the drop time with make_room (the server reorders)',
      id: 'c3',
      kind: 'move',
      delta: -s(34),
      expected: [op('move_clip', { clip_id: 'c3', timeline_start_ms: s(1), make_room: true })],
    },
    {
      name: 'a reorder that changes nothing sends nothing (R15)',
      id: 'c2',
      kind: 'move',
      delta: -s(1), // onto c1, nearer its end: c2's own position
      expected: [],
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
      modifiers: { ripple: true },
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
      modifiers: { ripple: true },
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
  const item = doc.tracks[1]!.kind === 'overlay' ? doc.tracks[1]!.items![0]! : undefined!

  it.each([
    ['move', s(1), op('update_text', { text_id: 't1', timeline_start_ms: s(3) })],
    ['trim-start', s(1), op('update_text', { text_id: 't1', timeline_start_ms: s(3), duration_ms: s(2) })],
    ['trim-end', -s(1), op('update_text', { text_id: 't1', duration_ms: s(2) })],
  ] as const)('%s by %i ms', (kind, delta, expected) => {
    expect(textDrag(item, kind, delta, ctx()).operations).toEqual([expected])
  })
})

// --- make room (plan 04) ---

const clipsOf = (builder: ReturnType<typeof project>) => videoClips(builder.build().doc)
/** A 0-5 s, B 5-10 s, C 10-15 s */
const abc = () =>
  clipsOf(
    project()
      .clip('A', asset('a', s(5)))
      .clip('B', asset('b', s(5)))
      .clip('C', asset('c', s(5))),
  )
/** A 0-5 s, gap, C 10-15 s */
const aGapC = () =>
  clipsOf(
    project()
      .clip('A', asset('a', s(5)))
      .gap(s(5))
      .clip('C', asset('c', s(5))),
  )

/** The resulting track as "id start-end" in seconds, in timeline order. */
function layout(clips: VideoClip[], dropS: number, durationS: number, movingId?: string): string {
  const plan = makeRoom(clips, s(dropS), s(durationS), movingId)
  const placed = { id: movingId ?? 'new', start: plan.start, duration: s(durationS) }
  return [
    ...clips
      .filter((c) => c.id !== movingId)
      .map((c) => ({
        id: c.id,
        start: plan.moved[c.id] ?? c.timeline_start_ms,
        duration: clipDuration(c),
      })),
    placed,
  ]
    .toSorted((a, b) => a.start - b.start)
    .map((c) => `${c.id} ${c.start / 1000}-${(c.start + c.duration) / 1000}`)
    .join(' | ')
}

describe('makeRoom: the canonical cases of plan 04 §4.1 (same rows as cases/operations/make_room.json)', () => {
  it.each<[string, () => VideoClip[], number, string | undefined, string]>([
    ['R1 library drop onto B, nearer its start', abc, 6, undefined, 'A 0-5 | new 5-8 | B 8-13 | C 13-18'],
    ['R2 library drop onto B, nearer its end', abc, 9, undefined, 'A 0-5 | B 5-10 | new 10-13 | C 13-18'],
    ['R3 a tie goes to the start', abc, 7.5, undefined, 'A 0-5 | new 5-8 | B 8-13 | C 13-18'],
    [
      'R4 on a boundary counts as inside the clip starting there',
      abc,
      5,
      undefined,
      'A 0-5 | new 5-8 | B 8-13 | C 13-18',
    ],
    ['R5 after the end', abc, 20, undefined, 'A 0-5 | B 5-10 | C 10-15 | new 20-23'],
    ['R6 gap that fits', aGapC, 6, undefined, 'A 0-5 | new 6-9 | C 10-15'],
    ['R7 gap too small: push by the shortfall', aGapC, 8, undefined, 'A 0-5 | new 8-11 | C 11-16'],
  ])('%s', (_, clips, drop, movingId, expected) => {
    expect(layout(clips(), drop, 3, movingId)).toBe(expected)
  })

  it.each<[string, () => VideoClip[], string, number, string]>([
    ['R9 move C onto A, nearer its start', abc, 'C', 1, 'C 0-5 | A 5-10 | B 10-15'],
    ['R10 move A onto C, nearer its end', abc, 'A', 14, 'B 0-5 | C 5-10 | A 10-15'],
    ['R11 move A onto C, nearer its start', abc, 'A', 11, 'B 0-5 | A 5-10 | C 10-15'],
    ['R12 move into free space: the old slot stays', abc, 'A', 20, 'B 5-10 | C 10-15 | A 20-25'],
    [
      'R13 move into a gap too small',
      () =>
        clipsOf(
          project()
            .clip('A', asset('a', s(5)))
            .gap(s(5))
            .clip('C', asset('c', s(5)))
            .gap(s(5))
            .clip('B', asset('b', s(5))),
        ),
      'B',
      7,
      'A 0-5 | B 7-12 | C 12-17',
    ],
    ['R14 a nudge into its own space pushes by the shortfall', abc, 'B', 6, 'A 0-5 | B 6-11 | C 11-16'],
    ['R15 a reorder that changes nothing', abc, 'B', 4, 'A 0-5 | B 5-10 | C 10-15'],
  ])('%s', (_, clips, movingId, drop, expected) => {
    expect(layout(clips(), drop, 5, movingId)).toBe(expected)
  })

  it('reports which clips move and whether it was a reorder', () => {
    expect(makeRoom(abc(), s(6), s(3))).toEqual({ start: s(5), reorder: true, moved: { B: s(8), C: s(13) } })
    expect(makeRoom(aGapC(), s(6), s(3))).toEqual({ start: s(6), reorder: false, moved: {} })
  })
})
