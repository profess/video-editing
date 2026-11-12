import { asset, project, s } from '@/test/builders'

import { activeTexts, frameSlotAt, nextClip, slotAt, textBoxStyle } from './scheduler'

/** c1 0-10s (source 5-15), gap 10-12s, c2 12-22s */
const doc = project()
  .clip('c1', asset('a1', s(15)), { src: [s(5), s(15)] })
  .gap(s(2))
  .clip('c2', asset('a2', s(10)))
  .text('t1', 'Intro', { at: 0, dur: s(3), position: 'top' })
  .text('t2', 'Late', { at: s(11), dur: s(2) })
  .build().doc

describe('slotAt', () => {
  it.each([
    [0, { clip: 'c1', sourceMs: s(5) }],
    [s(4), { clip: 'c1', sourceMs: s(9) }],
    [s(12), { clip: 'c2', sourceMs: 0 }],
    [s(21.999), { clip: 'c2', sourceMs: 9999 }],
  ])('at %i ms plays %o', (ms, expected) => {
    const slot = slotAt(doc, ms)
    expect(slot.kind === 'clip' && { clip: slot.clip.id, sourceMs: slot.sourceMs }).toEqual(expected)
  })

  it.each([
    [s(10), s(12)],
    [s(11), s(12)],
    [s(22), null],
  ])('at %i ms is a gap until %o', (ms, until) => {
    expect(slotAt(doc, ms)).toEqual({ kind: 'gap', untilMs: until })
  })
})

describe('frameSlotAt (paused)', () => {
  it('shows the last frame of the final clip at the very end', () => {
    const slot = frameSlotAt(doc, s(22), 60)
    expect(slot.kind === 'clip' && [slot.clip.id, Math.round(slot.sourceMs)]).toEqual(['c2', 9983])
  })

  it('still shows black in a gap', () => {
    expect(frameSlotAt(doc, s(11), 60)).toEqual({ kind: 'gap', untilMs: s(12) })
  })
})

it('preloads the next clip after the current one', () => {
  const [c1, c2] = doc.tracks[0]!.kind === 'video' ? doc.tracks[0]!.clips! : []
  expect(nextClip(doc, c1!)?.id).toBe('c2')
  expect(nextClip(doc, c2!)).toBeUndefined()
})

it.each([
  [s(1), ['t1']],
  [s(3), []],
  [s(11.5), ['t2']],
])('texts on screen at %i ms: %o', (ms, ids) => {
  expect(activeTexts(doc, ms).map((t) => t.id)).toEqual(ids)
})

describe('textBoxStyle mirrors the renderer', () => {
  const base = { font_size: 64, color: '#FFFFFF', background: false } as const

  it.each([
    ['top', { top: '8%' }],
    ['bottom', { bottom: '8%' }],
    ['center', { top: '50%', transform: 'translate(-50%, -50%)' }],
  ] as const)('%s position', (position, expected) => {
    expect(textBoxStyle({ ...base, position }, 540, 1080)).toMatchObject(expected)
  })

  it('scales font size and box padding with the stage', () => {
    expect(textBoxStyle({ ...base, position: 'bottom', background: true }, 540, 1080)).toMatchObject({
      fontSize: '32px',
      padding: '6px',
      background: 'rgba(0, 0, 0, 0.5)',
    })
  })
})
