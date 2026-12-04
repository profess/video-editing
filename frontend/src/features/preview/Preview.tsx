import {
  PauseIcon,
  PlayIcon,
  SkipBackIcon,
  SkipForwardIcon,
  StepBackIcon,
  StepForwardIcon,
} from 'lucide-react'
import { useCallback, useRef, useState } from 'react'

import { useAssets, useEditorStore, useProjectDocument } from '@/features/editor/model'
import { documentDuration, type ProjectDocument } from '@/shared/api/types'
import { useElementSize } from '@/shared/hooks/useElementSize'
import { formatTime, frameAt, frameTime } from '@/shared/lib/time'
import { cn } from '@/shared/lib/utils'
import { Button } from '@/shared/ui/button'

import { activeTexts, textBoxStyle } from './scheduler'
import { previewSrc } from './source'
import { usePlaybackEngine } from './usePlaybackEngine'

export function Preview({ projectId }: { projectId: string }) {
  const doc = useProjectDocument(projectId)
  const videoA = useRef<HTMLVideoElement>(null)
  const videoB = useRef<HTMLVideoElement>(null)
  const assets = useAssets(projectId).data
  const srcFor = useCallback(
    (assetId: string) =>
      previewSrc(
        assets?.find((a) => a.id === assetId),
        assetId,
      ),
    [assets],
  )
  const engine = usePlaybackEngine(doc, [videoA, videoB], srcFor)
  const [frameBox, setFrameBox] = useState<HTMLDivElement | null>(null)
  const area = useElementSize(frameBox)

  if (!doc) return null
  const { width, height } = doc.settings
  // Fit the project frame inside the available area (letterboxed like the export).
  const scale = Math.min(area.width / width, area.height / height) || 0
  const stage = { width: width * scale, height: height * scale }

  return (
    <div className="flex h-full flex-col">
      <div ref={setFrameBox} className="relative flex flex-1 items-center justify-center overflow-hidden p-3">
        <div className="relative overflow-hidden bg-black shadow-lg" style={stage} aria-label="Preview">
          {/* Double-buffered: one plays, the other preloads the next clip. */}
          <video
            ref={videoA}
            playsInline
            preload="auto"
            className={videoClass(engine.showing !== null && engine.activeIndex === 0)}
          />
          <video
            ref={videoB}
            playsInline
            preload="auto"
            className={videoClass(engine.showing !== null && engine.activeIndex === 1)}
          />
          {engine.showing && engine.unplayable.has(srcFor(engine.showing)) && (
            <div className="absolute inset-0 flex items-center justify-center bg-black/80 p-4 text-center text-xs text-muted-foreground">
              Preview unavailable for this format. It will still appear in the export.
            </div>
          )}
          <TextOverlay doc={doc} stageHeight={stage.height} />
        </div>
      </div>
      <Transport doc={doc} />
    </div>
  )
}

const videoClass = (visible: boolean) =>
  cn('absolute inset-0 size-full object-contain', visible ? 'visible' : 'invisible')

function TextOverlay({ doc, stageHeight }: { doc: ProjectDocument; stageHeight: number }) {
  const playheadMs = useEditorStore((s) => s.playheadMs)
  return (
    <>
      {activeTexts(doc, playheadMs).map((item) => (
        <div
          key={item.id}
          className="pointer-events-none absolute leading-tight whitespace-pre"
          style={{
            fontFamily: '"DejaVu Sans", Verdana, sans-serif',
            ...textBoxStyle(item.style, stageHeight, doc.settings.height),
          }}
        >
          {item.text}
        </div>
      ))}
    </>
  )
}

function Transport({ doc }: { doc: ProjectDocument }) {
  const playing = useEditorStore((s) => s.playing)
  const playheadMs = useEditorStore((s) => s.playheadMs)
  const setPlaying = useEditorStore((s) => s.setPlaying)
  const setPlayhead = useEditorStore((s) => s.setPlayhead)
  const duration = documentDuration(doc)
  const fps = doc.settings.fps
  const step = (frames: number) => {
    setPlaying(false)
    setPlayhead(Math.min(duration, Math.max(0, frameTime(frameAt(playheadMs, fps) + frames, fps))))
  }

  return (
    <div className="flex items-center justify-center gap-1 border-t px-3 py-1.5">
      <Button variant="ghost" size="icon-sm" aria-label="Go to start" onClick={() => setPlayhead(0)}>
        <SkipBackIcon />
      </Button>
      <Button variant="ghost" size="icon-sm" aria-label="Previous frame" onClick={() => step(-1)}>
        <StepBackIcon />
      </Button>
      <Button
        size="icon"
        aria-label={playing ? 'Pause' : 'Play'}
        disabled={duration === 0}
        onClick={() => {
          if (!playing && playheadMs >= duration) setPlayhead(0)
          setPlaying(!playing)
        }}
      >
        {playing ? <PauseIcon /> : <PlayIcon />}
      </Button>
      <Button variant="ghost" size="icon-sm" aria-label="Next frame" onClick={() => step(1)}>
        <StepForwardIcon />
      </Button>
      <Button variant="ghost" size="icon-sm" aria-label="Go to end" onClick={() => setPlayhead(duration)}>
        <SkipForwardIcon />
      </Button>
      <span className="ml-3 font-mono text-xs tabular-nums text-muted-foreground">
        {formatTime(playheadMs)} / {formatTime(duration)}
      </span>
    </div>
  )
}
