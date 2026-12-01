/**
 * Time helpers. All times are integer milliseconds (`Ms`), matching the backend.
 * Frame maths mirrors the backend renderer (round half up), so the UI snaps to the same
 * frames the export will use.
 */

/** Integer milliseconds. An alias (not a brand) so generated API types flow through. */
export type Ms = number

export const s = (seconds: number): Ms => Math.round(seconds * 1000)

/** Nearest frame index at `fps`, rounding halves up (same as the backend's frame_at). */
export function frameAt(ms: Ms, fps: number): number {
  return Math.floor((ms * fps * 2 + 1000) / 2000)
}

/** Time of a frame boundary, rounded to whole ms. */
export function frameTime(frame: number, fps: number): Ms {
  return Math.round((frame * 1000) / fps)
}

export function snapToFrame(ms: Ms, fps: number): Ms {
  return frameTime(frameAt(ms, fps), fps)
}

/** One frame, rounded up: the shortest allowed clip or text (backend min_duration_ms). */
export function minDuration(fps: number): Ms {
  return Math.ceil(1000 / fps)
}

/** 12345 -> "0:12.345", 62000 -> "1:02.000". */
export function formatTime(ms: Ms): string {
  const sign = ms < 0 ? '-' : ''
  const total = Math.abs(Math.round(ms))
  const minutes = Math.floor(total / 60000)
  const seconds = Math.floor((total % 60000) / 1000)
  const millis = total % 1000
  return `${sign}${minutes}:${String(seconds).padStart(2, '0')}.${String(millis).padStart(3, '0')}`
}

/** Compact form for labels: 12000 -> "0:12", 12500 -> "0:12.5". */
export function formatShort(ms: Ms): string {
  const full = formatTime(ms)
  return full.replace(/\.?0+$/, '')
}

/**
 * Parse user input: "1:02.5", "0:12", "12.5" (seconds) or "12.5s". Returns null if invalid.
 */
export function parseTime(text: string): Ms | null {
  const value = text.trim().replace(/s$/, '')
  const match = /^(?:(\d+):)?(\d+(?:\.\d+)?)$/.exec(value)
  if (!match) return null
  const minutes = match[1] ? Number(match[1]) : 0
  const seconds = Number(match[2])
  if (match[1] && seconds >= 60) return null
  return Math.round((minutes * 60 + seconds) * 1000)
}
