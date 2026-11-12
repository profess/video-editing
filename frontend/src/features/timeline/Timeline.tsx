import {
  BotIcon,
  MagnetIcon,
  ScissorsIcon,
  Trash2Icon,
  TypeIcon,
  ZoomInIcon,
  ZoomOutIcon,
} from 'lucide-react'
import { useEffect, useMemo, useState, type DragEvent, type PointerEvent } from 'react'

import { useAssets, useEditorStore, useProjectDocument } from '@/features/editor/model'
import { documentDuration, textItems, videoClips } from '@/shared/api/types'
import { formatShort } from '@/shared/lib/time'
import { cn } from '@/shared/lib/utils'
import { Button } from '@/shared/ui/button'
import { Kbd } from '@/shared/ui/kbd'
import { Separator } from '@/shared/ui/separator'
import { Toggle } from '@/shared/ui/toggle'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/shared/ui/tooltip'

import { useTimelineActions } from './actions'
import { msToPx, pxToMs, snapBlock, snapTargets, tickStep } from './geometry'
import { ClipBlock, TextBlock } from './TimelineItems'

/** MIME type used when dragging an asset from the media library onto the timeline. */
export const ASSET_DRAG_TYPE = 'application/x-editor-asset'

const HEADER_WIDTH = 72
const TAIL_MS = 10_000

export function Timeline({ projectId }: { projectId: string }) {
  const doc = useProjectDocument(projectId)
  const assets = useAssets(projectId).data
  const pxPerSecond = useEditorStore((s) => s.pxPerSecond)
  const selection = useEditorStore((s) => s.selection)
  const dragPreview = useEditorStore((s) => s.dragPreview)
  const agentRunning = useEditorStore((s) => s.agentRunning)
  const actions = useTimelineActions(projectId)
  const [scrollElement, setScrollElement] = useState<HTMLDivElement | null>(null)
  const [dropAt, setDropAt] = useState<number | null>(null)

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

  if (!doc) return null

  const clips = videoClips(doc)
  const texts = textItems(doc)
  const contentMs = documentDuration(doc) + TAIL_MS
  const contentWidth = msToPx(contentMs, pxPerSecond)

  const timeFromClientX = (clientX: number): number => {
    const box = scrollElement?.getBoundingClientRect()
    const scroll = scrollElement?.scrollLeft ?? 0
    return Math.max(0, pxToMs(clientX - (box?.left ?? 0) - HEADER_WIDTH + scroll, pxPerSecond))
  }

  const seek = (event: PointerEvent<HTMLDivElement>) => {
    if (event.button !== 0) return
    const { setPlayhead, select } = useEditorStore.getState()
    setPlayhead(timeFromClientX(event.clientX))
    if (event.target === event.currentTarget) select(null)
  }

  const dropTime = (event: DragEvent<HTMLDivElement>, assetDurationMs: number): number => {
    const { snapping, playheadMs } = useEditorStore.getState()
    const ctx = { fps: doc.settings.fps, pxPerSecond, targets: snapping ? snapTargets(doc, playheadMs) : [] }
    return Math.max(0, snapBlock(timeFromClientX(event.clientX), assetDurationMs, ctx))
  }

  const onDragOver = (event: DragEvent<HTMLDivElement>) => {
    if (!event.dataTransfer.types.includes(ASSET_DRAG_TYPE)) return
    event.preventDefault()
    event.dataTransfer.dropEffect = 'copy'
    setDropAt(dropTime(event, 0))
  }

  const onDrop = (event: DragEvent<HTMLDivElement>) => {
    const assetId = event.dataTransfer.getData(ASSET_DRAG_TYPE)
    setDropAt(null)
    if (!assetId) return
    event.preventDefault()
    const asset = assetById.get(assetId)
    void actions.addClip(assetId, dropTime(event, asset?.duration_ms ?? 0))
  }

  return (
    <div className="flex h-full flex-col bg-card/40">
      <TimelineToolbar projectId={projectId} />
      {agentRunning && (
        <div className="flex items-center gap-2 border-b bg-amber-500/10 px-3 py-1.5 text-xs text-amber-200">
          <BotIcon className="size-3.5" />
          The agent is editing. Manual edits now will make the agent's edit fail.
        </div>
      )}
      <div
        ref={setScrollElement}
        className="relative flex-1 overflow-auto"
        onDragOver={onDragOver}
        onDragLeave={() => setDropAt(null)}
        onDrop={onDrop}
      >
        <div className="relative" style={{ width: contentWidth + HEADER_WIDTH, minWidth: '100%' }}>
          <Ruler contentMs={contentMs} pxPerSecond={pxPerSecond} onSeek={seek} />
          <TrackRow label="Text" onPointerDown={seek}>
            {texts.map((item) => (
              <TextBlock
                key={item.id}
                projectId={projectId}
                doc={doc}
                item={item}
                pxPerSecond={pxPerSecond}
                selected={selection?.kind === 'text' && selection.id === item.id}
                preview={dragPreview?.kind === 'text' && dragPreview.id === item.id ? dragPreview : null}
              />
            ))}
          </TrackRow>
          <TrackRow label="Video" tall onPointerDown={seek}>
            {clips.map((clip) => (
              <ClipBlock
                key={clip.id}
                projectId={projectId}
                doc={doc}
                clip={clip}
                label={assetById.get(clip.asset_id)?.original_filename ?? 'clip'}
                assetDurationMs={assetById.get(clip.asset_id)?.duration_ms ?? clip.source_out_ms}
                pxPerSecond={pxPerSecond}
                selected={selection?.kind === 'clip' && selection.id === clip.id}
                preview={dragPreview?.kind === 'clip' && dragPreview.id === clip.id ? dragPreview : null}
              />
            ))}
            {clips.length === 0 && (
              <span className="pointer-events-none absolute inset-0 flex items-center px-4 text-xs text-muted-foreground">
                Drag media here
              </span>
            )}
          </TrackRow>
          {dropAt !== null && (
            <div
              className="pointer-events-none absolute top-0 bottom-0 z-30 w-0.5 bg-emerald-400"
              style={{ left: HEADER_WIDTH + msToPx(dropAt, pxPerSecond) }}
            />
          )}
          <Playhead pxPerSecond={pxPerSecond} />
        </div>
      </div>
    </div>
  )
}

function TrackRow({
  label,
  tall,
  children,
  onPointerDown,
}: {
  label: string
  tall?: boolean
  children: React.ReactNode
  onPointerDown: (event: PointerEvent<HTMLDivElement>) => void
}) {
  return (
    <div className={cn('flex border-b', tall ? 'h-16' : 'h-10')}>
      <div
        className="sticky left-0 z-20 flex shrink-0 items-center border-r bg-card px-3 text-xs font-medium text-muted-foreground"
        style={{ width: HEADER_WIDTH }}
      >
        {label}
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
  onSeek,
}: {
  contentMs: number
  pxPerSecond: number
  onSeek: (event: PointerEvent<HTMLDivElement>) => void
}) {
  const step = tickStep(pxPerSecond)
  const ticks = Array.from({ length: Math.floor(contentMs / step) + 1 }, (_, i) => i * step)
  return (
    <div className="sticky top-0 z-20 flex h-7 border-b bg-card">
      <div className="sticky left-0 z-20 shrink-0 border-r bg-card" style={{ width: HEADER_WIDTH }} />
      <div className="relative flex-1 cursor-pointer" onPointerDown={onSeek} aria-label="Timeline ruler">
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

function Playhead({ pxPerSecond }: { pxPerSecond: number }) {
  const playheadMs = useEditorStore((s) => s.playheadMs)
  return (
    <div
      className="pointer-events-none absolute top-0 bottom-0 z-30 w-px bg-red-500"
      style={{ left: HEADER_WIDTH + msToPx(playheadMs, pxPerSecond) }}
    >
      <div className="absolute -top-0 -left-1.5 size-3 rotate-45 bg-red-500" />
    </div>
  )
}

function TimelineToolbar({ projectId }: { projectId: string }) {
  const actions = useTimelineActions(projectId)
  const selection = useEditorStore((s) => s.selection)
  const snapping = useEditorStore((s) => s.snapping)
  const setSnapping = useEditorStore((s) => s.setSnapping)
  const zoomBy = useEditorStore((s) => s.zoomBy)

  return (
    <div className="flex items-center gap-1 border-b px-2 py-1">
      <ToolButton label="Split at playhead" shortcut="S" onClick={() => void actions.split()}>
        <ScissorsIcon />
      </ToolButton>
      <ToolButton
        label="Delete selection"
        shortcut="Del"
        disabled={!selection}
        onClick={() => void actions.deleteSelection(false)}
      >
        <Trash2Icon />
      </ToolButton>
      <ToolButton
        label="Ripple delete (close the gap)"
        shortcut="⇧Del"
        disabled={selection?.kind !== 'clip'}
        onClick={() => void actions.deleteSelection(true)}
      >
        <Trash2Icon className="text-amber-400" />
      </ToolButton>
      <ToolButton label="Add text at playhead" shortcut="T" onClick={() => void actions.addText()}>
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
          Drag to move · <Kbd>Alt</Kbd> insert · <Kbd>Shift</Kbd> ripple trim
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
