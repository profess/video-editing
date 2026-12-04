export interface Rect {
  x: number
  y: number
  width: number
  height: number
}

/** Fit a w×h picture inside a W×H canvas keeping its aspect, centred, in whole pixels
 * (the FFmpeg export's `force_original_aspect_ratio=decrease` + `pad`). */
export function containRect(w: number, h: number, W: number, H: number): Rect {
  let width: number
  let height: number
  if (w * H > W * h) {
    width = W
    height = Math.floor((2 * h * W + w) / (2 * w))
  } else {
    height = H
    width = Math.floor((2 * w * H + h) / (2 * h))
  }
  return { x: Math.floor((W - width) / 2), y: Math.floor((H - height) / 2), width, height }
}
