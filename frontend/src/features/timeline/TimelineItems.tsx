/** Clip and text blocks on the timeline: rendering, selection, and drag/trim handles. */
import { memo } from 'react'

import { useEditProject, useEditorStore, type DragPreview } from '@/features/editor/model'
import { clipDuration, type ProjectDocument, type TextItem, type VideoClip, op } from '@/shared/api/types'
import { formatShort } from '@/shared/lib/time'
import { cn } from '@/shared/lib/utils'

import { assetHue, clipDrag, msToPx, snapTargets, textDrag, type SnapContext } from './geometry'
import { useDragGesture } from './useDragGesture'

function snapContext(doc: ProjectDocument, excludeId: string): SnapContext {
  const { pxPerSecond, snapping, playheadMs } = useEditorStore.getState()
  return {
    fps: doc.settings.fps,
    pxPerSecond,
    targets: snapping ? snapTargets(doc, playheadMs, excludeId) : [],
  }
}

function TrimHandle({
  side,
  onPointerDown,
}: {
  side: 'start' | 'end'
  onPointerDown: React.PointerEventHandler<HTMLElement>
}) {
  return (
    <span
      aria-hidden
      data-testid={`trim-${side}`}
      onPointerDown={onPointerDown}
      className={cn(
        'absolute inset-y-0 z-10 w-1.5 cursor-ew-resize bg-white/0 transition-colors group-hover:bg-white/40',
        side === 'start' ? 'left-0 rounded-l-md' : 'right-0 rounded-r-md',
      )}
    />
  )
}

interface ClipBlockProps {
  projectId: string
  doc: ProjectDocument
  clip: VideoClip
  label: string
  assetDurationMs: number
  pxPerSecond: number
  selected: boolean
  movingAway?: boolean
  preview: Extract<DragPreview, { kind: 'clip' }> | null
  /** Where this clip would be pushed by the drag in progress (make room, plan 04). */
  shiftedStartMs?: number
}

export const ClipBlock = memo(function ClipBlock({
  projectId,
  doc,
  clip,
  label,
  assetDurationMs,
  pxPerSecond,
  selected,
  movingAway,
  preview,
  shiftedStartMs,
}: ClipBlockProps) {
  const { commit } = useEditProject(projectId)
  const select = useEditorStore((s) => s.select)
  const shown =
    preview ?? (shiftedStartMs === undefined ? clip : { ...clip, timeline_start_ms: shiftedStartMs })
  const duration = clipDuration(shown)
  const gesture = useDragGesture({
    compute: (kind, deltaMs, modifiers, destination) =>
      clipDrag(doc, clip, assetDurationMs, kind, deltaMs, modifiers, snapContext(doc, clip.id), destination),
    commit,
    onClick: () => select({ kind: 'clip', id: clip.id }),
  })
  const hue = assetHue(clip.asset_id)

  return (
    <button
      type="button"
      aria-label={`Clip ${label}, ${formatShort(shown.timeline_start_ms)} to ${formatShort(shown.timeline_start_ms + duration)}`}
      aria-pressed={selected}
      onPointerDown={gesture.onPointerDown('move')}
      onPointerMove={gesture.onPointerMove}
      onPointerUp={gesture.onPointerUp}
      onPointerCancel={gesture.onPointerCancel}
      onFocus={() => select({ kind: 'clip', id: clip.id })}
      className={cn(
        'group absolute inset-y-1 overflow-hidden rounded-md border text-left text-xs shadow-sm outline-none select-none',
        'cursor-grab active:cursor-grabbing focus-visible:ring-2 focus-visible:ring-ring',
        selected ? 'ring-2 ring-primary' : '',
        movingAway ? 'opacity-0' : preview ? 'opacity-80' : '',
        // Clips pushed aside by a drag slide instead of jumping.
        preview ? '' : 'transition-[left] duration-150 ease-out',
      )}
      style={{
        left: msToPx(shown.timeline_start_ms, pxPerSecond),
        width: Math.max(2, msToPx(duration, pxPerSecond)),
        background: `hsl(${hue} 55% 32%)`,
        borderColor: `hsl(${hue} 60% 45%)`,
      }}
    >
      <TrimHandle side="start" onPointerDown={gesture.onPointerDown('trim-start')} />
      <span className="pointer-events-none block truncate px-2 pt-1.5 font-medium text-white">{label}</span>
      <span className="pointer-events-none block truncate px-2 text-[10px] text-white/70">
        {formatShort(shown.source_in_ms)}–{formatShort(shown.source_out_ms)}
      </span>
      <TrimHandle side="end" onPointerDown={gesture.onPointerDown('trim-end')} />
    </button>
  )
})

/** Where a library asset being dragged over the timeline would land. */
export function GhostClip({
  label,
  startMs,
  durationMs,
  pxPerSecond,
}: {
  label: string
  startMs: number
  durationMs: number
  pxPerSecond: number
}) {
  return (
    <div
      aria-hidden
      data-testid="ghost-clip"
      data-start-ms={startMs}
      className="pointer-events-none absolute inset-y-1 z-20 truncate rounded-md border-2 border-dashed border-emerald-400 bg-emerald-400/10 px-2 pt-1.5 text-xs font-medium text-emerald-200"
      style={{ left: msToPx(startMs, pxPerSecond), width: Math.max(2, msToPx(durationMs, pxPerSecond)) }}
    >
      {label}
    </div>
  )
}

interface TextBlockProps {
  projectId: string
  doc: ProjectDocument
  item: TextItem
  pxPerSecond: number
  selected: boolean
  movingAway?: boolean
  preview: Extract<DragPreview, { kind: 'text' }> | null
}

export const TextBlock = memo(function TextBlock({
  projectId,
  doc,
  item,
  pxPerSecond,
  selected,
  movingAway,
  preview,
}: TextBlockProps) {
  const { commit } = useEditProject(projectId)
  const select = useEditorStore((s) => s.select)
  const shown = preview ?? item
  const gesture = useDragGesture({
    compute: (kind, deltaMs, _modifiers, destination) => {
      const source = doc.tracks.find(
        (track) => track.kind === 'overlay' && track.items.some((entry) => entry.id === item.id),
      )
      if (!source || source.locked)
        return { preview: null, operations: [], rejection: 'This track is locked.' }
      const result = textDrag(item, kind, deltaMs, snapContext(doc, item.id))
      if (kind !== 'move' || destination === undefined) return result
      const target =
        destination &&
        'trackId' in destination &&
        doc.tracks.find((track) => track.id === destination.trackId)
      if (!target || target.kind !== 'overlay' || target.locked)
        return {
          preview: null,
          operations: [],
          rejection:
            target && target.locked
              ? 'The destination track is locked.'
              : 'Text can only move to an overlay track.',
        }
      if (target === source || result.preview?.kind !== 'text') return result
      return {
        preview: { ...result.preview, targetRow: target.id },
        operations: [
          op('update_text', {
            text_id: item.id,
            track_id: target.id,
            timeline_start_ms: result.preview.timeline_start_ms,
          }),
        ],
      }
    },
    commit,
    onClick: () => select({ kind: 'text', id: item.id }),
  })

  return (
    <button
      type="button"
      aria-label={`Text “${item.text}”, ${formatShort(shown.timeline_start_ms)} to ${formatShort(shown.timeline_start_ms + shown.duration_ms)}`}
      aria-pressed={selected}
      onPointerDown={gesture.onPointerDown('move')}
      onPointerMove={gesture.onPointerMove}
      onPointerUp={gesture.onPointerUp}
      onPointerCancel={gesture.onPointerCancel}
      onFocus={() => select({ kind: 'text', id: item.id })}
      className={cn(
        'group absolute inset-y-1 overflow-hidden rounded-md border border-violet-400/60 bg-violet-500/30 text-left text-xs outline-none select-none',
        'cursor-grab active:cursor-grabbing focus-visible:ring-2 focus-visible:ring-ring',
        selected ? 'ring-2 ring-primary' : '',
        movingAway ? 'opacity-0' : preview ? 'opacity-80' : '',
      )}
      style={{
        left: msToPx(shown.timeline_start_ms, pxPerSecond),
        width: Math.max(2, msToPx(shown.duration_ms, pxPerSecond)),
      }}
    >
      <TrimHandle side="start" onPointerDown={gesture.onPointerDown('trim-start')} />
      <span className="pointer-events-none block truncate px-2 py-1.5 text-violet-100">“{item.text}”</span>
      <TrimHandle side="end" onPointerDown={gesture.onPointerDown('trim-end')} />
    </button>
  )
})
