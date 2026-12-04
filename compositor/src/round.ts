import type { ProjectDocument } from './types'

/** floor((2a + b) / 2b): integer round-half-up of a/b for non-negative integers. */
export function roundHalfUp(a: number, b: number): number {
  return Math.floor((2 * a + b) / (2 * b))
}

/** Nearest frame index for a time (same as backend `render/compiler.frame_at`). */
export function frameAt(ms: number, fps: number): number {
  return roundHalfUp(ms * fps, 1000)
}

/** End of the last clip or text item on any track (ms); 0 for an empty document. */
export function endMs(doc: ProjectDocument): number {
  let end = 0
  for (const track of doc.tracks) {
    if (track.kind === 'overlay') {
      for (const item of track.items) end = Math.max(end, item.timeline_start_ms + item.duration_ms)
    } else {
      for (const clip of track.clips)
        end = Math.max(end, clip.timeline_start_ms + clip.source_out_ms - clip.source_in_ms)
    }
  }
  return end
}

export function durationFrames(doc: ProjectDocument): number {
  return frameAt(endMs(doc), doc.settings.fps)
}
