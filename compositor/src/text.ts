import type { Rect } from './fit'
import { roundHalfUp } from './round'
import type { TextStyle } from './types'

export const FONT_FAMILY = '"DejaVu Sans"'
export const BOX_PADDING = 12
export const BOX_COLOR = 'rgba(0, 0, 0, 0.5)'

/** One measured line (from CanvasRenderingContext2D.measureText). */
export interface LineMetrics {
  text: string
  width: number
  ascent: number
  descent: number
}

export interface TextBox {
  lines: { text: string; x: number; baseline: number }[]
  box: Rect | null
}

/** Where text goes, matching the FFmpeg export's drawtext (DECISIONS 019): the block (widest
 * line × ink height) is centred horizontally with lines left-aligned inside it; `top` puts the
 * block top at 8 % of the height, `bottom` its bottom at 92 %, `center` centres it; a
 * background box grows 12 px around the block. Pure: the caller measures the lines. */
export function textLayout(lines: LineMetrics[], lineAdvance: number, style: TextStyle, W: number, H: number): TextBox {
  if (lines.length === 0) return { lines: [], box: null }
  const width = Math.max(...lines.map((l) => l.width))
  const first = lines[0]!
  const last = lines[lines.length - 1]!
  const height = first.ascent + (lines.length - 1) * lineAdvance + last.descent
  const top =
    style.position === 'top'
      ? roundHalfUp(8 * H, 100)
      : style.position === 'center'
        ? Math.floor((H - height) / 2)
        : roundHalfUp(92 * H, 100) - height
  const x = (W - width) / 2
  return {
    lines: lines.map((l, i) => ({ text: l.text, x, baseline: top + first.ascent + i * lineAdvance })),
    box: style.background
      ? { x: x - BOX_PADDING, y: top - BOX_PADDING, width: width + 2 * BOX_PADDING, height: height + 2 * BOX_PADDING }
      : null,
  }
}

type Ctx2D = CanvasRenderingContext2D | OffscreenCanvasRenderingContext2D

/** Draw one text item with the bundled font (the host must have loaded DejaVu Sans). */
export function drawText(ctx: Ctx2D, text: string, style: TextStyle, W: number, H: number): void {
  ctx.font = `${style.font_size}px ${FONT_FAMILY}`
  ctx.textAlign = 'left'
  ctx.textBaseline = 'alphabetic'
  const parts = text.split('\n')
  const metrics = parts.map((part) => {
    const m = ctx.measureText(part)
    return { text: part, width: m.width, ascent: m.actualBoundingBoxAscent, descent: m.actualBoundingBoxDescent }
  })
  const probe = ctx.measureText(parts[0] ?? '')
  const layout = textLayout(metrics, probe.fontBoundingBoxAscent + probe.fontBoundingBoxDescent, style, W, H)
  if (layout.box) {
    ctx.fillStyle = BOX_COLOR
    ctx.fillRect(layout.box.x, layout.box.y, layout.box.width, layout.box.height)
  }
  ctx.fillStyle = style.color
  for (const line of layout.lines) ctx.fillText(line.text, line.x, line.baseline)
}
