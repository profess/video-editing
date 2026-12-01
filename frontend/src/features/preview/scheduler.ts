/**
 * Pure playback scheduling: what is on screen at a timeline time, what plays next, and
 * where text sits. Mirrors the backend renderer so the preview matches the export.
 */
import {
  clipEnd,
  textEnd,
  textItems,
  videoClips,
  type ProjectDocument,
  type TextItem,
  type TextStyle,
  type VideoClip,
} from '@/shared/api/types'
import type { Ms } from '@/shared/lib/time'

export type Slot = { kind: 'clip'; clip: VideoClip; sourceMs: Ms } | { kind: 'gap'; untilMs: Ms | null }

/** The clip (and position inside its source) at `ms`, or the gap and when it ends. */
export function slotAt(doc: ProjectDocument, ms: Ms): Slot {
  for (const clip of videoClips(doc)) {
    if (clip.timeline_start_ms <= ms && ms < clipEnd(clip)) {
      return { kind: 'clip', clip, sourceMs: clip.source_in_ms + (ms - clip.timeline_start_ms) }
    }
  }
  const next = videoClips(doc).find((clip) => clip.timeline_start_ms > ms)
  return { kind: 'gap', untilMs: next ? next.timeline_start_ms : null }
}

/**
 * What to show while paused at `ms`. Like slotAt, except that at the very end of the
 * timeline it shows the last frame of a clip ending there instead of black.
 */
export function frameSlotAt(doc: ProjectDocument, ms: Ms, fps: number): Slot {
  const slot = slotAt(doc, ms)
  if (slot.kind === 'clip' || slot.untilMs !== null) return slot
  const last = videoClips(doc).find((clip) => clipEnd(clip) === ms)
  if (!last) return slot
  return { kind: 'clip', clip: last, sourceMs: Math.max(last.source_in_ms, last.source_out_ms - 1000 / fps) }
}

/** The clip that starts next after `clip` ends (the one to preload). */
export function nextClip(doc: ProjectDocument, clip: VideoClip): VideoClip | undefined {
  const end = clipEnd(clip)
  return videoClips(doc).find((c) => c.id !== clip.id && c.timeline_start_ms >= end)
}

export function activeTexts(doc: ProjectDocument, ms: Ms): TextItem[] {
  return textItems(doc).filter((item) => item.timeline_start_ms <= ms && ms < textEnd(item))
}

/**
 * CSS for a text item on a stage `stageHeight` px tall showing a project `projectHeight`
 * px tall. Matches the renderer: centred horizontally, top at 8 %, bottom edge at 92 %.
 */
export function textBoxStyle(style: TextStyle, stageHeight: number, projectHeight: number) {
  const scale = stageHeight / projectHeight
  const vertical =
    style.position === 'top'
      ? { top: '8%' }
      : style.position === 'center'
        ? { top: '50%', transform: 'translate(-50%, -50%)' }
        : { bottom: '8%' }
  return {
    left: '50%',
    transform: 'translateX(-50%)',
    ...vertical,
    fontSize: `${(style.font_size ?? 64) * scale}px`,
    color: style.color ?? '#FFFFFF',
    padding: style.background ? `${12 * scale}px` : 0,
    background: style.background ? 'rgba(0, 0, 0, 0.5)' : 'transparent',
  }
}
