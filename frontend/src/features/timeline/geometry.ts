/**
 * Pure timeline maths: pixel/ms conversion, snapping, ruler ticks, and turning a drag
 * gesture into (a) a preview of the item and (b) the operation group to commit.
 * No React, no store: everything here is unit-tested in geometry.test.ts.
 */
import {
  clipDuration,
  clipEnd,
  op,
  textEnd,
  textItems,
  videoClips,
  type Operation,
  type ProjectDocument,
  type TextItem,
  type VideoClip,
} from '@/shared/api/types'
import { minDuration, snapToFrame, type Ms } from '@/shared/lib/time'

import type { DragPreview } from '@/features/editor/model'

export const SNAP_THRESHOLD_PX = 8

export const msToPx = (ms: Ms, pxPerSecond: number): number => (ms * pxPerSecond) / 1000
export const pxToMs = (px: number, pxPerSecond: number): Ms => (px * 1000) / pxPerSecond

/** Edges an item can snap to: 0, every clip/text edge (except the dragged item's), the playhead. */
export function snapTargets(doc: ProjectDocument, playheadMs: Ms, excludeId?: string): Ms[] {
  const targets = new Set<Ms>([0, playheadMs])
  for (const clip of videoClips(doc)) {
    if (clip.id === excludeId) continue
    targets.add(clip.timeline_start_ms)
    targets.add(clipEnd(clip))
  }
  for (const item of textItems(doc)) {
    if (item.id === excludeId) continue
    targets.add(item.timeline_start_ms)
    targets.add(textEnd(item))
  }
  return [...targets].toSorted((a, b) => a - b)
}

/** The closest target within the pixel threshold, or null. */
export function nearestTarget(ms: Ms, targets: Ms[], pxPerSecond: number): Ms | null {
  const limit = pxToMs(SNAP_THRESHOLD_PX, pxPerSecond)
  let best: Ms | null = null
  for (const target of targets) {
    const distance = Math.abs(target - ms)
    if (distance <= limit && (best === null || distance < Math.abs(best - ms))) best = target
  }
  return best
}

export interface SnapContext {
  fps: number
  pxPerSecond: number
  /** Empty when snapping is off; frame snapping always applies. */
  targets: Ms[]
}

/** Snap one edge: to a target if close, otherwise to the nearest frame. */
export function snapEdge(ms: Ms, ctx: SnapContext): Ms {
  return nearestTarget(ms, ctx.targets, ctx.pxPerSecond) ?? snapToFrame(ms, ctx.fps)
}

/**
 * Snap a block that moves as a whole: whichever of its two edges is closer to a target
 * wins; otherwise the start snaps to a frame.
 */
export function snapBlock(start: Ms, duration: Ms, ctx: SnapContext): Ms {
  const byStart = nearestTarget(start, ctx.targets, ctx.pxPerSecond)
  const byEnd = nearestTarget(start + duration, ctx.targets, ctx.pxPerSecond)
  const candidates = [
    byStart === null ? null : byStart - start,
    byEnd === null ? null : byEnd - (start + duration),
  ].filter((d): d is number => d !== null)
  if (candidates.length === 0) return snapToFrame(start, ctx.fps)
  const shift = candidates.reduce((a, b) => (Math.abs(a) <= Math.abs(b) ? a : b))
  return start + shift
}

const TICK_STEPS: Ms[] = [100, 250, 500, 1000, 2000, 5000, 10000, 15000, 30000, 60000, 120000, 300000]

/** Ruler label spacing: the smallest step that leaves at least `minPx` between labels. */
export function tickStep(pxPerSecond: number, minPx = 72): Ms {
  return TICK_STEPS.find((step) => msToPx(step, pxPerSecond) >= minPx) ?? TICK_STEPS[TICK_STEPS.length - 1]!
}

export type DragKind = 'move' | 'trim-start' | 'trim-end'

export interface DragModifiers {
  /** Alt: insert-move (reorder) for clips. */
  insert: boolean
  /** Shift: ripple for trims. */
  ripple: boolean
}

export interface DragResult {
  preview: DragPreview
  operations: Operation[]
}

/** A clip drag of `deltaMs` → preview + operations (empty when nothing would change). */
export function clipDrag(
  doc: ProjectDocument,
  clip: VideoClip,
  assetDurationMs: Ms,
  kind: DragKind,
  deltaMs: Ms,
  modifiers: DragModifiers,
  ctx: SnapContext,
): DragResult {
  const duration = clipDuration(clip)
  const min = minDuration(ctx.fps)
  const base = {
    kind: 'clip' as const,
    id: clip.id,
    timeline_start_ms: clip.timeline_start_ms,
    source_in_ms: clip.source_in_ms,
    source_out_ms: clip.source_out_ms,
  }

  if (kind === 'move' && modifiers.insert) {
    // Insert-move: drop at the nearest clip boundary (or 0) in the current timeline.
    const raw = clip.timeline_start_ms + deltaMs
    const boundaries = [
      0,
      ...videoClips(doc)
        .filter((c) => c.id !== clip.id)
        .flatMap((c) => [c.timeline_start_ms, clipEnd(c)]),
    ]
    const insertAt = boundaries.reduce((a, b) => (Math.abs(b - raw) < Math.abs(a - raw) ? b : a))
    const preview = { ...base, timeline_start_ms: insertAt, insertAt }
    if (insertAt === clip.timeline_start_ms || insertAt === clipEnd(clip)) return { preview, operations: [] }
    // The backend measures the insert point after lifting the clip out of the timeline.
    const afterLift = insertAt >= clipEnd(clip) ? insertAt - duration : insertAt
    return {
      preview,
      operations: [op('move_clip', { clip_id: clip.id, timeline_start_ms: afterLift, insert: true })],
    }
  }

  if (kind === 'move') {
    const start = Math.max(0, snapBlock(clip.timeline_start_ms + deltaMs, duration, ctx))
    const preview = { ...base, timeline_start_ms: start }
    return {
      preview,
      operations:
        start === clip.timeline_start_ms
          ? []
          : [op('move_clip', { clip_id: clip.id, timeline_start_ms: start })],
    }
  }

  if (kind === 'trim-end') {
    const end = snapEdge(clipEnd(clip) + deltaMs, ctx)
    const out = clamp(
      clip.source_in_ms + (end - clip.timeline_start_ms),
      clip.source_in_ms + min,
      assetDurationMs,
    )
    const preview = { ...base, source_out_ms: out }
    return {
      preview,
      operations:
        out === clip.source_out_ms
          ? []
          : [op('trim_clip', { clip_id: clip.id, source_out_ms: out, ripple: modifiers.ripple })],
    }
  }

  // trim-start: dragging the left edge by d moves the in point by d.
  const start = snapEdge(clip.timeline_start_ms + deltaMs, ctx)
  const lowest = Math.max(-clip.source_in_ms, modifiers.ripple ? -Infinity : -clip.timeline_start_ms)
  const d = clamp(start - clip.timeline_start_ms, lowest, duration - min)
  const sourceIn = clip.source_in_ms + d
  if (d === 0) return { preview: base, operations: [] }
  if (modifiers.ripple) {
    // Ripple trim: the clip keeps its start, later items close up (backend trim_clip semantics).
    return {
      preview: { ...base, source_in_ms: sourceIn },
      operations: [op('trim_clip', { clip_id: clip.id, source_in_ms: sourceIn, ripple: true })],
    }
  }
  // Plain head trim: the right edge stays put. Order the pair so no intermediate state overlaps.
  const newStart = clip.timeline_start_ms + d
  const trim = op('trim_clip', { clip_id: clip.id, source_in_ms: sourceIn })
  const move = op('move_clip', { clip_id: clip.id, timeline_start_ms: newStart })
  return {
    preview: { ...base, timeline_start_ms: newStart, source_in_ms: sourceIn },
    operations: d > 0 ? [trim, move] : [move, trim],
  }
}

/** A text drag of `deltaMs` → preview + update_text (empty when nothing would change). */
export function textDrag(item: TextItem, kind: DragKind, deltaMs: Ms, ctx: SnapContext): DragResult {
  const min = minDuration(ctx.fps)
  let start = item.timeline_start_ms
  let duration = item.duration_ms
  if (kind === 'move') {
    start = Math.max(0, snapBlock(item.timeline_start_ms + deltaMs, item.duration_ms, ctx))
  } else if (kind === 'trim-start') {
    start = clamp(snapEdge(item.timeline_start_ms + deltaMs, ctx), 0, textEnd(item) - min)
    duration = textEnd(item) - start
  } else {
    duration = Math.max(min, snapEdge(textEnd(item) + deltaMs, ctx) - item.timeline_start_ms)
  }
  const preview: DragPreview = { kind: 'text', id: item.id, timeline_start_ms: start, duration_ms: duration }
  const changed = start !== item.timeline_start_ms || duration !== item.duration_ms
  return {
    preview,
    operations: changed
      ? [
          op('update_text', {
            text_id: item.id,
            ...(start !== item.timeline_start_ms ? { timeline_start_ms: start } : {}),
            ...(duration !== item.duration_ms ? { duration_ms: duration } : {}),
          }),
        ]
      : [],
  }
}

const HUES = [210, 150, 30, 280, 340, 90, 190, 0]

/** Stable colour per asset, so pieces of the same source look related. */
export function assetHue(assetId: string): number {
  let hash = 0
  for (const char of assetId) hash = (hash * 31 + char.charCodeAt(0)) | 0
  return HUES[Math.abs(hash) % HUES.length]!
}

function clamp(value: number, low: number, high: number): number {
  return Math.min(high, Math.max(low, value))
}

/** The clip under a timeline time (start inclusive, end exclusive), if any. */
export function clipAt(doc: ProjectDocument, ms: Ms): VideoClip | undefined {
  return videoClips(doc).find((c) => c.timeline_start_ms <= ms && ms < clipEnd(c))
}
