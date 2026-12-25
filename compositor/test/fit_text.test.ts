/** The shared cases for containRect and textLayout; the desktop app runs them too. */
import cases from '../cases/fit_text.json'
import { containRect } from '../src/fit'
import { textLayout } from '../src/text'
import type { TextStyle } from '../src/types'

it.each(cases.contain_rect)(
  'containRect($width×$height into $canvas_width×$canvas_height)',
  ({ width, height, canvas_width, canvas_height, expected }) => {
    expect(containRect(width, height, canvas_width, canvas_height)).toEqual(expected)
  },
)

it.each(cases.text_layout)('textLayout: $name', ({ position, background, lines, expected, box }) => {
  const style: TextStyle = {
    font_size: 64,
    color: '#FFFFFF',
    position: position as TextStyle['position'],
    background,
  }
  expect(textLayout(lines, 75, style, 1920, 1080)).toEqual({ lines: expected, box })
})
