/**
 * Pure timeline maths: pixel/ms conversion, snapping, ruler ticks, the make-room rule, and
 * turning a drag gesture into (a) a preview of the item and (b) the operation group to commit.
 * No React, no store: everything here is unit-tested in geometry.test.ts.
 */
import {
  clipDuration,
  clipEnd,
  op,
  textEnd,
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

/** Edges an item can snap to: 0, every clip/text edge (except the dragged item's), and the
 * playhead (pass `null` when the playhead itself is what moves). */
export function snapTargets(doc: ProjectDocument, playheadMs: Ms | null, excludeId?: string): Ms[] {
  const targets = new Set<Ms>([0])
  if (playheadMs !== null) targets.add(playheadMs)
  for (const clip of doc.tracks.flatMap((track) => (track.kind === 'overlay' ? [] : track.clips))) {
    if (clip.id === excludeId) continue
    targets.add(clip.timeline_start_ms)
    targets.add(clipEnd(clip))
  }
  for (const item of doc.tracks.flatMap((track) => (track.kind === 'overlay' ? track.items : []))) {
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
 * Playhead position for a seek or scrub to `rawMs` (plan 05): clamped to [0, durationMs], then
 * snapped to a target when close (snapping on) or else to the nearest frame.
 */
export function scrubTime(rawMs: Ms, durationMs: Ms, ctx: SnapContext): Ms {
  const clamped = Math.min(Math.max(rawMs, 0), durationMs)
  return Math.min(Math.max(snapEdge(clamped, ctx), 0), durationMs)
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
  /** Shift: ripple for trims. */
  ripple: boolean
}

export interface RoomPlan {
  /** Start of the placed clip in the resulting timeline. */
  start: Ms
  /** True when dropped onto a clip (inserted at its nearest edge; a move closes its old slot). */
  reorder: boolean
  /** Resulting start of every *other* clip whose start changes (clip id → ms). */
  moved: Record<string, Ms>
}

/**
 * The make-room rule (plan 04 §2.1), mirroring the backend's `operations/placement.py` for
 * the live drag preview. `dropMs` is measured on the timeline as it is now.
 * - Dropped inside another clip: insert at its nearest edge (ties go to the start); a moved
 *   clip's old slot closes first; everything from the insert point moves right.
 * - Dropped in empty space: land exactly there; later clips move right by the shortfall.
 * Text is not previewed (it follows on commit).
 */
export function makeRoom(clips: VideoClip[], dropMs: Ms, durationMs: Ms, movingId?: string): RoomPlan {
  const moving = movingId === undefined ? undefined : clips.find((c) => c.id === movingId)
  const others = clips.filter((c) => c.id !== movingId)
  const starts = new Map(others.map((c) => [c.id, c.timeline_start_ms]))
  const shift = (from: Ms, delta: Ms) => {
    for (const [id, start] of starts) if (start >= from) starts.set(id, start + delta)
  }
  const target = others.find((c) => c.timeline_start_ms <= dropMs && dropMs < clipEnd(c))

  let start: Ms
  if (target) {
    const [from, to] = [target.timeline_start_ms, clipEnd(target)]
    start = dropMs - from <= to - dropMs ? from : to
    if (moving) {
      const [oldEnd, length] = [clipEnd(moving), clipDuration(moving)]
      shift(oldEnd, -length) // close the moved clip's old slot
      if (start >= oldEnd) start -= length
    }
    shift(start, durationMs)
  } else {
    const following = others.map((c) => c.timeline_start_ms).filter((s) => s >= dropMs)
    if (following.length > 0) {
      const nearest = Math.min(...following)
      const shortfall = dropMs + durationMs - nearest
      if (shortfall > 0) shift(nearest, shortfall)
    }
    start = dropMs
  }

  const moved: Record<string, Ms> = {}
  for (const clip of others) {
    const next = starts.get(clip.id)!
    if (next !== clip.timeline_start_ms) moved[clip.id] = next
  }
  return { start, reorder: target !== undefined, moved }
}

export interface DragResult {
  preview: DragPreview | null
  operations: Operation[]
  rejection?: string
}

/** A clip drag of `deltaMs` → preview + operations (empty when nothing would change). */
export type DropRow = { trackId: string } | { newKind: 'video' | 'audio' } | null | undefined

export function rowAt(x: number, y: number): DropRow {
  if (!document.elementFromPoint) return undefined
  const row = document.elementFromPoint(x, y)?.closest<HTMLElement>('[data-track-id], [data-new-track]')
  const kind = row?.dataset.newTrack
  if (kind === 'video' || kind === 'audio') return { newKind: kind }
  return row?.dataset.trackId ? { trackId: row.dataset.trackId } : null
}

export function clipDrag(
  doc: ProjectDocument,
  clip: VideoClip,
  assetDurationMs: Ms,
  kind: DragKind,
  deltaMs: Ms,
  modifiers: DragModifiers,
  ctx: SnapContext,
  destination?: DropRow,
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

  const source = doc.tracks.find(
    (track) => track.kind !== 'overlay' && track.clips.some((item) => item.id === clip.id),
  )
  if (!source || source.locked) return { preview: null, operations: [], rejection: 'This track is locked.' }
  if (kind === 'move') {
    if (destination === null)
      return { preview: null, operations: [], rejection: 'Drop the clip on a media track.' }
    const target =
      destination && 'trackId' in destination
        ? doc.tracks.find((track) => track.id === destination.trackId)
        : source
    const newKind = destination && 'newKind' in destination ? destination.newKind : undefined
    if (
      !target ||
      target.kind === 'overlay' ||
      target.kind !== source.kind ||
      target.locked ||
      (newKind && newKind !== source.kind)
    ) {
      return {
        preview: null,
        operations: [],
        rejection: target?.locked
          ? 'The destination track is locked.'
          : 'Clips can only move between tracks of the same kind.',
      }
    }
    // Every move makes room (plan 04): the operation carries the drop time, the preview the result.
    const drop = Math.max(0, snapBlock(clip.timeline_start_ms + deltaMs, duration, ctx))
    const plan = makeRoom(
      newKind ? [] : target.clips,
      drop,
      duration,
      target === source ? clip.id : undefined,
    )
    const preview = {
      ...base,
      timeline_start_ms: plan.start,
      others: plan.moved,
      targetRow: newKind ? `new-${newKind}` : target.id,
    }
    const unchanged =
      !newKind &&
      target === source &&
      plan.start === clip.timeline_start_ms &&
      Object.keys(plan.moved).length === 0
    return {
      preview,
      operations: unchanged
        ? []
        : [
            op('move_clip', {
              clip_id: clip.id,
              timeline_start_ms: drop,
              make_room: true,
              ...(newKind
                ? { new_track: { kind: newKind } }
                : target !== source
                  ? { track_id: target.id }
                  : {}),
            }),
          ],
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
