import { clipDuration, textItems, videoClips, type VideoClip } from '@/shared/api/types'
import { asset, project, s } from '@/test/builders'

import cases from '../../../../cases/timeline/geometry.json'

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
  type DragKind,
  type SnapContext,
} from './geometry'

const A3 = asset('a3', s(10))

const ctx = (overrides: Partial<SnapContext> = {}): SnapContext => ({
  fps: 60,
  pxPerSecond: 100, // 8 px snap threshold = 80 ms
  targets: [],
  ...overrides,
})

describe('conversions and ticks', () => {
  it('converts between ms and px', () => {
    expect(msToPx(1500, 40)).toBe(60)
    expect(pxToMs(60, 40)).toBe(1500)
  })

  it.each(cases.tick_step)(
    'at $px_per_second px/s labels every $step_ms ms',
    ({ px_per_second, step_ms }) => {
      expect(tickStep(px_per_second)).toBe(step_ms)
    },
  )
})

describe('scrubTime (plan 05)', () => {
  it.each(cases.scrub_time)('$name', ({ raw_ms, duration_ms, targets, expected }) => {
    expect(scrubTime(raw_ms, duration_ms, ctx({ targets }))).toBe(expected)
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

  it.each(cases.snap_block)('$name', ({ start_ms, duration_ms, targets, expected }) => {
    expect(snapBlock(start_ms, duration_ms, ctx({ targets }))).toBe(expected)
  })
})

/** The shared cases (cases/timeline/geometry.json) use the desktop app's kind names. */
const dragKind = (kind: string) => kind.replace('_', '-') as DragKind

describe('clipDrag commits the right operation group', () => {
  it.each(cases.clip_drag)('$name', ({ clips, id, kind, delta_ms, ripple, operations }) => {
    const builder = clips.reduce(
      (built, c) =>
        built.clip(c.id, asset(`asset-${c.id}`, c.asset_duration_ms), {
          src: [c.source_in_ms, c.source_out_ms],
          at: c.timeline_start_ms,
        }),
      project(),
    )
    const doc = builder.build().doc
    const target = videoClips(doc).find((c) => c.id === id)!
    const duration = clips.find((c) => c.id === id)!.asset_duration_ms
    const result = clipDrag(doc, target, duration, dragKind(kind), delta_ms, { ripple }, ctx())
    expect(result.operations).toEqual(operations.map(({ op, params }) => ({ op, params })))
  })
})

describe('textDrag', () => {
  it.each(cases.text_drag)('$name', ({ timeline_start_ms, duration_ms, kind, delta_ms, params }) => {
    const doc = project().text('t1', 'Intro', { at: timeline_start_ms, dur: duration_ms }).build().doc
    const item = textItems(doc)[0]!
    expect(textDrag(item, dragKind(kind), delta_ms, ctx()).operations).toEqual([
      { op: 'update_text', params: { text_id: 't1', ...params } },
    ])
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
