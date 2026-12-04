import { containRect } from '../src/fit'
import { textLayout } from '../src/text'

it.each([
  [1920, 1080, 1920, 1080, { x: 0, y: 0, width: 1920, height: 1080 }],
  [720, 1280, 1920, 1080, { x: 656, y: 0, width: 608, height: 1080 }],
  [640, 360, 1280, 720, { x: 0, y: 0, width: 1280, height: 720 }],
  [1080, 1080, 1920, 1080, { x: 420, y: 0, width: 1080, height: 1080 }],
  [1920, 800, 1920, 1080, { x: 0, y: 140, width: 1920, height: 800 }],
  [1278, 718, 1280, 720, { x: 0, y: 0, width: 1280, height: 719 }],
])('containRect(%i×%i into %i×%i)', (w, h, W, H, expected) => {
  expect(containRect(w, h, W, H)).toEqual(expected)
})

const STYLE = { font_size: 64, color: '#FFFFFF', position: 'bottom' as const, background: false }
const line = (text: string, width: number) => ({ text, width, ascent: 50, descent: 10 })

it.each([
  ['top', { x: 860, baseline: 86 + 50 }],
  ['center', { x: 860, baseline: Math.floor((1080 - 60) / 2) + 50 }],
  ['bottom', { x: 860, baseline: 994 - 60 + 50 }],
] as const)('textLayout puts one line at the %s', (position, expected) => {
  const layout = textLayout([line('Hello', 200)], 75, { ...STYLE, position }, 1920, 1080)
  expect(layout.lines).toEqual([{ text: 'Hello', ...expected }])
  expect(layout.box).toBeNull()
})

it('textLayout stacks lines left-aligned in a centred block, with a 12 px box', () => {
  const layout = textLayout([line('Wide line', 400), line('Short', 100)], 75, { ...STYLE, background: true }, 1920, 1080)
  const top = 994 - (50 + 75 + 10)
  expect(layout.lines).toEqual([
    { text: 'Wide line', x: 760, baseline: top + 50 },
    { text: 'Short', x: 760, baseline: top + 50 + 75 },
  ])
  expect(layout.box).toEqual({ x: 748, y: top - 12, width: 424, height: 135 + 24 })
})

it('text wider than the frame is not wrapped', () => {
  const layout = textLayout([line('x'.repeat(200), 3000)], 75, STYLE, 1920, 1080)
  expect(layout.lines[0]?.x).toBe(-540)
})
