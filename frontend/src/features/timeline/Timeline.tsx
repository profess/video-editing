import {
  BotIcon,
  MagnetIcon,
  ScissorsIcon,
  Trash2Icon,
  TypeIcon,
  ZoomInIcon,
  ZoomOutIcon,
} from 'lucide-react'
import { useEffect, useMemo, useState, type DragEvent, type KeyboardEvent, type PointerEvent } from 'react'

import { toast } from 'sonner'

import {
  useAssets,
  useEditProject,
  useDisplayedDocument,
  useEditorStore,
  useIsProposedView,
} from '@/features/editor/model'
import { clipDuration, documentDuration, op, timelineRows, type Asset, type Track } from '@/shared/api/types'
import { formatShort, formatTime, frameAt, frameTime } from '@/shared/lib/time'
import { Button } from '@/shared/ui/button'
import { Kbd } from '@/shared/ui/kbd'
import { Separator } from '@/shared/ui/separator'
import { Toggle } from '@/shared/ui/toggle'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/shared/ui/tooltip'

import { TrackHeader, TrackMenu } from './TrackHeader'
import { useTimelineActions } from './actions'
import { makeRoom, msToPx, pxToMs, scrubTime, snapBlock, snapTargets, tickStep } from './geometry'
import { ClipBlock, GhostClip, TextBlock } from './TimelineItems'
import { useScrub, type ScrubHandlers } from './useScrub'

/** MIME type used when dragging an asset from the media library onto the timeline. */
export const ASSET_DRAG_TYPE = 'application/x-editor-asset'

export const HEADER_WIDTH = 176

/** Remove a library drag's ghost preview (not a clip or text drag in progress). */
function clearAssetPreview() {
  const { dragPreview, setDragPreview } = useEditorStore.getState()
  if (dragPreview?.kind === 'asset') setDragPreview(null)
}
const TAIL_MS = 10_000

const dropReason = (asset: Asset, target: Track | 'video' | 'audio'): string | undefined => {
  const kind = typeof target === 'string' ? target : target.kind
  if (typeof target !== 'string' && target.locked) return 'This track is locked.'
  if (kind === 'video' && !asset.has_video) return 'Audio-only files can’t go on the video track.'
  if (kind === 'audio' && !asset.has_audio) return 'This file has no audio track.'
  if (kind === 'overlay') return 'Media can’t go on an overlay track.'
}

export function Timeline({ projectId }: { projectId: string }) {
  const doc = useDisplayedDocument(projectId)
  const proposed = useIsProposedView()
  const assets = useAssets(projectId).data
  const pxPerSecond = useEditorStore((s) => s.pxPerSecond)
  const selection = useEditorStore((s) => s.selection)
  const dragPreview = useEditorStore((s) => s.dragPreview)
  const agentRunning = useEditorStore((s) => s.agentRunning)
  const actions = useTimelineActions(projectId)
  const { commit } = useEditProject(projectId)
  const [scrollElement, setScrollElement] = useState<HTMLDivElement | null>(null)

  const assetById = useMemo(() => new Map((assets ?? []).map((a) => [a.id, a])), [assets])

  // Ctrl/⌘ + wheel zooms. React wheel listeners are passive, so attach a native one.
  useEffect(() => {
    const element = scrollElement
    if (!element) return
    const onWheel = (event: WheelEvent) => {
      if (!event.ctrlKey && !event.metaKey) return
      event.preventDefault()
      useEditorStore.getState().zoomBy(event.deltaY < 0 ? 1.15 : 1 / 1.15)
    }
    element.addEventListener('wheel', onWheel, { passive: false })
    return () => element.removeEventListener('wheel', onWheel)
  }, [scrollElement])

  const timeFromClientX = (clientX: number): number => {
    const box = scrollElement?.getBoundingClientRect()
    const scroll = scrollElement?.scrollLeft ?? 0
    return Math.max(0, pxToMs(clientX - (box?.left ?? 0) - HEADER_WIDTH + scroll, pxPerSecond))
  }

  /** Snapping for the playhead: frames always; item edges when the magnet is on (not itself). */
  const playheadContext = () =>
    doc
      ? {
          durationMs: documentDuration(doc),
          ctx: {
            fps: doc.settings.fps,
            pxPerSecond,
            targets: useEditorStore.getState().snapping ? snapTargets(doc, null) : [],
          },
        }
      : null

  const scrub = useScrub({ timeAt: timeFromClientX, context: playheadContext })

  if (!doc) return null

  const rows = timelineRows(doc)
  const contentMs = documentDuration(doc) + TAIL_MS
  const contentWidth = msToPx(contentMs, pxPerSecond)

  // Click on empty track space: one seek (no drag, so a future marquee selection stays free).
  const seek = (event: PointerEvent<HTMLDivElement>) => {
    if (event.button !== 0) return
    const { setPlayhead, select } = useEditorStore.getState()
    const { ctx, durationMs } = playheadContext()!
    setPlayhead(scrubTime(timeFromClientX(event.clientX), durationMs, ctx))
    if (event.target === event.currentTarget) select(null)
  }

  const dropTime = (event: DragEvent<HTMLDivElement>, assetDurationMs: number): number => {
    const { snapping, playheadMs } = useEditorStore.getState()
    const ctx = { fps: doc.settings.fps, pxPerSecond, targets: snapping ? snapTargets(doc, playheadMs) : [] }
    return Math.max(0, snapBlock(timeFromClientX(event.clientX), assetDurationMs, ctx))
  }

  const dropHandlers = (target: Track | 'video' | 'audio') => {
    const newTrack = typeof target === 'string'
    const rowId = newTrack ? `new-${target}` : target.id
    return {
      onDragOver(event: DragEvent<HTMLDivElement>) {
        if (!event.dataTransfer.types.includes(ASSET_DRAG_TYPE) || proposed) return
        event.preventDefault()
        const { assetDrag, dragPreview: current, setDragPreview } = useEditorStore.getState()
        const asset = assetDrag && assetById.get(assetDrag.assetId)
        if (!asset || dropReason(asset, target)) {
          event.dataTransfer.dropEffect = 'none'
          clearAssetPreview()
          return
        }
        event.dataTransfer.dropEffect = 'copy'
        const clips = newTrack || target.kind === 'overlay' ? [] : target.clips
        const plan = makeRoom(clips, dropTime(event, asset.duration_ms), asset.duration_ms)
        if (
          current?.kind === 'asset' &&
          current.targetRow === rowId &&
          current.timeline_start_ms === plan.start &&
          JSON.stringify(current.others) === JSON.stringify(plan.moved)
        )
          return
        setDragPreview({
          kind: 'asset',
          assetId: asset.id,
          targetRow: rowId,
          timeline_start_ms: plan.start,
          duration_ms: asset.duration_ms,
          others: plan.moved,
        })
      },
      onDrop(event: DragEvent<HTMLDivElement>) {
        const id = event.dataTransfer.getData(ASSET_DRAG_TYPE)
        clearAssetPreview()
        if (!id || proposed) return
        event.preventDefault()
        const asset = assetById.get(id)
        if (!asset) return
        const reason = dropReason(asset, target)
        if (reason) {
          toast.error(reason)
          return
        }
        void actions.addClip(
          id,
          dropTime(event, asset.duration_ms),
          newTrack ? { new_track: { kind: target } } : { track_id: target.id },
        )
      },
    }
  }

  const ghost = (rowId: string) => {
    if (!dragPreview || dragPreview.targetRow !== rowId) return null
    if (dragPreview.kind === 'asset') {
      return (
        <GhostClip
          label={assetById.get(dragPreview.assetId)?.original_filename ?? 'clip'}
          startMs={dragPreview.timeline_start_ms}
          durationMs={dragPreview.duration_ms}
          pxPerSecond={pxPerSecond}
        />
      )
    }
    const source = rows.find((track) =>
      track.kind === 'overlay'
        ? track.items.some((item) => item.id === dragPreview.id)
        : track.clips.some((clip) => clip.id === dragPreview.id),
    )
    if (!source || source.id === rowId) return null
    const item =
      source.kind === 'overlay' ? source.items.find((entry) => entry.id === dragPreview.id) : undefined
    const clip =
      source.kind !== 'overlay' ? source.clips.find((entry) => entry.id === dragPreview.id) : undefined
    const label = clip ? assetById.get(clip.asset_id)?.original_filename : item?.text
    return (
      <GhostClip
        label={label ?? 'clip'}
        startMs={dragPreview.timeline_start_ms}
        durationMs={dragPreview.kind === 'clip' ? clipDuration(dragPreview) : dragPreview.duration_ms}
        pxPerSecond={pxPerSecond}
      />
    )
  }

  const newTrackZone = (kind: 'video' | 'audio') => (
    <div className="flex h-7 border-b border-dashed" data-new-track={kind} {...dropHandlers(kind)}>
      <span
        className="sticky left-0 z-10 shrink-0 bg-card px-2 text-xs leading-7 text-muted-foreground"
        style={{ width: HEADER_WIDTH }}
      >
        Drop to add a {kind} track
      </span>
      <div className="relative flex-1">{ghost(`new-${kind}`)}</div>
    </div>
  )

  return (
    <div className="flex h-full flex-col bg-card/40">
      <TimelineToolbar projectId={projectId} />
      <div className="border-b px-2 py-1">
        <TrackMenu disabled={proposed} add={(kind) => void commit([op('add_track', { kind })])} />
      </div>
      {proposed && (
        <div className="flex items-center gap-2 border-b bg-sky-500/10 px-3 py-1.5 text-xs text-sky-200">
          <BotIcon className="size-3.5" />
          Proposed (not saved)
        </div>
      )}
      {agentRunning && (
        <div className="flex items-center gap-2 border-b bg-amber-500/10 px-3 py-1.5 text-xs text-amber-200">
          <BotIcon className="size-3.5" />
          The agent is editing. Manual edits now will make the agent's edit fail.
        </div>
      )}
      <div
        ref={setScrollElement}
        className="relative flex-1 overflow-auto"
        onDragLeave={(event) => {
          // dragleave also fires when moving between children; only clear on leaving the timeline.
          if (!event.currentTarget.contains(event.relatedTarget as Node | null)) clearAssetPreview()
        }}
      >
        <div className="relative" style={{ width: contentWidth + HEADER_WIDTH, minWidth: '100%' }}>
          <Ruler contentMs={contentMs} pxPerSecond={pxPerSecond} scrub={scrub} />
          {!proposed && newTrackZone('video')}
          {rows.map((track, index) => {
            const main = track.id === doc.tracks.find((entry) => entry.kind === 'video')?.id
            const group = rows.filter((entry) => (entry.kind === 'audio') === (track.kind === 'audio'))
            const position = group.indexOf(track)
            const label = main
              ? 'Video'
              : track.kind === 'overlay' && track.name === 'Text'
                ? 'Text'
                : track.name
            const header = (
              <TrackHeader
                track={track}
                main={main}
                canDelete={
                  !track.locked && (!main || doc.tracks.filter((entry) => entry.kind === 'video').length > 1)
                }
                proposed={proposed}
                above={group[position - 1]}
                below={group[position + 1]}
                tracks={doc.tracks}
                commit={(operation) => void commit([operation])}
              />
            )
            return (
              <div key={track.id}>
                {track.kind === 'audio' && rows[index - 1]?.kind !== 'audio' && <Separator />}
                <TrackRow
                  label={label}
                  trackId={track.id}
                  header={header}
                  onPointerDown={seek}
                  {...dropHandlers(track)}
                >
                  {track.kind === 'overlay'
                    ? track.items.map((item) => (
                        <TextBlock
                          key={item.id}
                          projectId={projectId}
                          doc={doc}
                          item={item}
                          pxPerSecond={pxPerSecond}
                          selected={selection?.kind === 'text' && selection.id === item.id}
                          preview={
                            dragPreview?.kind === 'text' && dragPreview.id === item.id ? dragPreview : null
                          }
                          movingAway={
                            dragPreview?.kind === 'text' &&
                            dragPreview.id === item.id &&
                            !!dragPreview.targetRow &&
                            dragPreview.targetRow !== track.id
                          }
                        />
                      ))
                    : track.clips.map((clip) => (
                        <ClipBlock
                          key={clip.id}
                          projectId={projectId}
                          doc={doc}
                          clip={clip}
                          label={assetById.get(clip.asset_id)?.original_filename ?? 'clip'}
                          assetDurationMs={assetById.get(clip.asset_id)?.duration_ms ?? clip.source_out_ms}
                          pxPerSecond={pxPerSecond}
                          selected={selection?.kind === 'clip' && selection.id === clip.id}
                          preview={
                            dragPreview?.kind === 'clip' && dragPreview.id === clip.id ? dragPreview : null
                          }
                          movingAway={
                            dragPreview?.kind === 'clip' &&
                            dragPreview.id === clip.id &&
                            !!dragPreview.targetRow &&
                            dragPreview.targetRow !== track.id
                          }
                          shiftedStartMs={
                            dragPreview?.kind === 'clip' || dragPreview?.kind === 'asset'
                              ? dragPreview.others?.[clip.id]
                              : undefined
                          }
                        />
                      ))}
                  {ghost(track.id)}
                </TrackRow>
              </div>
            )
          })}
          {!proposed && newTrackZone('audio')}
          <Playhead
            pxPerSecond={pxPerSecond}
            fps={doc.settings.fps}
            durationMs={documentDuration(doc)}
            scrub={scrub}
          />
        </div>
      </div>
    </div>
  )
}

function TrackRow({
  label,
  header,
  trackId,
  onDragOver,
  onDrop,
  children,
  onPointerDown,
}: {
  label: string
  header: React.ReactNode
  trackId: string
  onDragOver: React.DragEventHandler<HTMLDivElement>
  onDrop: React.DragEventHandler<HTMLDivElement>
  children: React.ReactNode
  onPointerDown: (event: PointerEvent<HTMLDivElement>) => void
}) {
  return (
    <div className="flex h-16 border-b" data-track-id={trackId} onDragOver={onDragOver} onDrop={onDrop}>
      <div
        className="sticky left-0 z-20 flex shrink-0 items-center border-r bg-card px-3 text-xs font-medium text-muted-foreground"
        style={{ width: HEADER_WIDTH }}
      >
        {header}
      </div>
      <div
        className="relative flex-1"
        onPointerDown={onPointerDown}
        role="list"
        aria-label={`${label} track`}
      >
        {children}
      </div>
    </div>
  )
}

function Ruler({
  contentMs,
  pxPerSecond,
  scrub,
}: {
  contentMs: number
  pxPerSecond: number
  scrub: ScrubHandlers
}) {
  const step = tickStep(pxPerSecond)
  const ticks = Array.from({ length: Math.floor(contentMs / step) + 1 }, (_, i) => i * step)
  return (
    <div className="sticky top-0 z-20 flex h-7 border-b bg-card">
      <div className="sticky left-0 z-20 shrink-0 border-r bg-card" style={{ width: HEADER_WIDTH }} />
      <div
        className="relative flex-1 cursor-ew-resize touch-none"
        aria-label="Timeline ruler"
        onPointerDown={scrub.onRulerPointerDown}
        onPointerMove={scrub.onPointerMove}
        onPointerUp={scrub.onPointerUp}
        onPointerCancel={scrub.onPointerCancel}
      >
        {ticks.map((ms) => (
          <span
            key={ms}
            className="pointer-events-none absolute top-0 h-full border-l border-border pl-1 text-[10px] leading-7 text-muted-foreground"
            style={{ left: msToPx(ms, pxPerSecond) }}
          >
            {formatShort(ms)}
          </span>
        ))}
      </div>
    </div>
  )
}

/**
 * The playhead: a click-through line over the tracks, and a draggable head in the ruler that is
 * also a keyboard slider (←/→ one frame, Shift one second, Home/End). Plan 05.
 */
function Playhead({
  pxPerSecond,
  fps,
  durationMs,
  scrub,
}: {
  pxPerSecond: number
  fps: number
  durationMs: number
  scrub: ScrubHandlers
}) {
  const playheadMs = useEditorStore((s) => s.playheadMs)

  const onKeyDown = (event: KeyboardEvent<HTMLDivElement>) => {
    const frame = frameAt(playheadMs, fps)
    const targets: Record<string, number> = {
      ArrowLeft: event.shiftKey ? playheadMs - 1000 : frameTime(frame - 1, fps),
      ArrowRight: event.shiftKey ? playheadMs + 1000 : frameTime(frame + 1, fps),
      Home: 0,
      End: durationMs,
    }
    const target = targets[event.key]
    if (target === undefined) return
    event.preventDefault()
    event.stopPropagation()
    const { setPlaying, setPlayhead } = useEditorStore.getState()
    setPlaying(false)
    setPlayhead(scrubTime(target, durationMs, { fps, pxPerSecond, targets: [] }))
  }

  return (
    <div
      className="pointer-events-none absolute top-0 bottom-0 z-30 w-px bg-red-500"
      style={{ left: HEADER_WIDTH + msToPx(playheadMs, pxPerSecond) }}
    >
      <div
        role="slider"
        tabIndex={0}
        aria-label="Playhead"
        aria-orientation="horizontal"
        aria-valuemin={0}
        aria-valuemax={durationMs}
        aria-valuenow={playheadMs}
        aria-valuetext={formatTime(playheadMs)}
        className="pointer-events-auto absolute -top-0.5 -left-2 flex size-4 cursor-ew-resize touch-none items-start justify-center rounded-sm outline-none focus-visible:ring-2 focus-visible:ring-ring"
        onPointerDown={scrub.onHeadPointerDown}
        onPointerMove={scrub.onPointerMove}
        onPointerUp={scrub.onPointerUp}
        onPointerCancel={scrub.onPointerCancel}
        onKeyDown={onKeyDown}
      >
        <span className="mt-0.5 size-3 rotate-45 bg-red-500" />
      </div>
    </div>
  )
}

function TimelineToolbar({ projectId }: { projectId: string }) {
  const actions = useTimelineActions(projectId)
  const selection = useEditorStore((s) => s.selection)
  const snapping = useEditorStore((s) => s.snapping)
  const setSnapping = useEditorStore((s) => s.setSnapping)
  const zoomBy = useEditorStore((s) => s.zoomBy)
  // Edit-only controls are disabled while a proposal is shown (plan 09 §4.3).
  const proposed = useIsProposedView()

  return (
    <div className="flex items-center gap-1 border-b px-2 py-1">
      <ToolButton
        label="Split at playhead"
        shortcut="S"
        disabled={proposed}
        onClick={() => void actions.split()}
      >
        <ScissorsIcon />
      </ToolButton>
      <ToolButton
        label="Delete selection"
        shortcut="Del"
        disabled={!selection || proposed}
        onClick={() => void actions.deleteSelection(false)}
      >
        <Trash2Icon />
      </ToolButton>
      <ToolButton
        label="Ripple delete (close the gap)"
        shortcut="⇧Del"
        disabled={selection?.kind !== 'clip' || proposed}
        onClick={() => void actions.deleteSelection(true)}
      >
        <Trash2Icon className="text-amber-400" />
      </ToolButton>
      <ToolButton
        label="Add text at playhead"
        shortcut="T"
        disabled={proposed}
        onClick={() => void actions.addText()}
      >
        <TypeIcon />
      </ToolButton>
      <Separator orientation="vertical" className="mx-1 h-5" />
      <Tooltip>
        <TooltipTrigger asChild>
          <Toggle size="sm" pressed={snapping} onPressedChange={setSnapping} aria-label="Snapping">
            <MagnetIcon />
          </Toggle>
        </TooltipTrigger>
        <TooltipContent>Snap to edges and playhead</TooltipContent>
      </Tooltip>
      <div className="ml-auto flex items-center gap-1">
        <span className="mr-2 hidden text-[11px] text-muted-foreground lg:inline">
          Drag to move · drop on a clip to insert · <Kbd>Shift</Kbd> ripple trim
        </span>
        <ToolButton label="Zoom out" onClick={() => zoomBy(1 / 1.5)}>
          <ZoomOutIcon />
        </ToolButton>
        <ToolButton label="Zoom in" onClick={() => zoomBy(1.5)}>
          <ZoomInIcon />
        </ToolButton>
      </div>
    </div>
  )
}

function ToolButton({
  label,
  shortcut,
  children,
  ...props
}: React.ComponentProps<typeof Button> & { label: string; shortcut?: string }) {
  return (
    <Tooltip>
      <TooltipTrigger asChild>
        <Button variant="ghost" size="icon-sm" aria-label={label} {...props}>
          {children}
        </Button>
      </TooltipTrigger>
      <TooltipContent>
        {label}
        {shortcut && <Kbd className="ml-2">{shortcut}</Kbd>}
      </TooltipContent>
    </Tooltip>
  )
}
