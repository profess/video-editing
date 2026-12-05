import {
  PauseIcon,
  PlayIcon,
  SkipBackIcon,
  SkipForwardIcon,
  StepBackIcon,
  StepForwardIcon,
} from 'lucide-react'
import { loadFont } from '@editor/compositor'
import fontUrl from '@editor/compositor/DejaVuSans.ttf?url'
import { useEffect, useMemo, useRef, useState } from 'react'

import { useAssets, useDisplayedDocument, useEditorStore, useIsProposedView } from '@/features/editor/model'
import { documentDuration, type ProjectDocument } from '@/shared/api/types'
import { useElementSize } from '@/shared/hooks/useElementSize'
import { formatTime, frameAt, frameTime } from '@/shared/lib/time'
import { Button } from '@/shared/ui/button'

import { PreviewEngine, type PreviewStatus } from './engine'

let font: Promise<boolean> | undefined
const previewFont = () =>
  (font ??= loadFont(fontUrl).then(
    () => true,
    () => false,
  ))

export function Preview({ projectId }: { projectId: string }) {
  // The displayed document (saved, or the open proposal in Proposed view, plan 09).
  const doc = useDisplayedDocument(projectId)
  const proposed = useIsProposedView()
  const soloTrackIds = useEditorStore((state) => state.soloTrackIds)
  const assets = useAssets(projectId).data
  const [canvas, setCanvas] = useState<HTMLCanvasElement | null>(null)
  const [host, setHost] = useState<HTMLDivElement | null>(null)
  const [frameBox, setFrameBox] = useState<HTMLDivElement | null>(null)
  const [fontReady, setFontReady] = useState<boolean | null>(null)
  const [status, setStatus] = useState<PreviewStatus>()
  const area = useElementSize(frameBox)
  const dpr = usePixelRatio()
  const engine = useRef<PreviewEngine | null>(null)
  const { width, height } = doc?.settings ?? { width: 1, height: 1 }
  const scale = Math.min(area.width / width, area.height / height) || 0
  const stage = { width: width * scale, height: height * scale }
  const backingScale = Math.min(1, scale * dpr)
  const backingWidth = Math.max(1, Math.round(width * backingScale))
  const backingHeight = Math.max(1, Math.round(height * backingScale))
  const inputs = useMemo(
    () =>
      doc && {
        doc,
        soloTrackIds,
        assets,
        width: backingWidth,
        height: backingHeight,
        fontReady: fontReady === true,
      },
    [doc, assets, soloTrackIds, backingWidth, backingHeight, fontReady],
  )
  const current = useRef(inputs)

  useEffect(() => {
    let mounted = true
    void previewFont().then((ready) => {
      if (mounted) setFontReady(ready)
    })
    return () => {
      mounted = false
    }
  }, [])
  useEffect(() => {
    current.current = inputs
    if (inputs) engine.current?.update(inputs)
  }, [inputs])
  useEffect(() => {
    if (!canvas || !host || !current.current) return
    const instance = new PreviewEngine(canvas, host, current.current, setStatus)
    engine.current = instance
    return () => {
      instance.close()
      engine.current = null
    }
  }, [canvas, host])

  if (!doc) return null
  return (
    <div className="flex h-full flex-col">
      <div ref={setFrameBox} className="relative flex flex-1 items-center justify-center overflow-hidden p-3">
        <div className="relative overflow-hidden bg-black shadow-lg" style={stage}>
          <canvas ref={setCanvas} className="size-full" aria-label="Preview" />
          <div ref={setHost} className="pointer-events-none absolute inset-0" />
        </div>
      </div>
      <div aria-live="polite" className="flex flex-wrap gap-2 px-3 text-xs text-muted-foreground">
        {proposed && <span className="font-medium text-sky-300">Proposed (not saved)</span>}
        {status?.error && <span>{status.error}</span>}
        {status?.buffering && <span>Buffering…</span>}
        {status?.approximate && <span>Approximate preview</span>}
        {fontReady === false && <span>Preview text font unavailable</span>}
        {[...(status?.unavailable ?? [])].map(([id, asset]) => (
          <span key={id}>
            {asset.name}:{' '}
            {asset.status === 'preparing'
              ? 'Preparing preview…'
              : asset.status === 'failed'
                ? 'Preview failed'
                : 'Media missing'}
          </span>
        ))}
      </div>
      <Transport doc={doc} />
    </div>
  )
}

function usePixelRatio(): number {
  const [ratio, setRatio] = useState(window.devicePixelRatio)
  useEffect(() => {
    const match = window.matchMedia?.(`(resolution: ${ratio}dppx)`)
    const change = () => setRatio(window.devicePixelRatio)
    match?.addEventListener('change', change)
    return () => match?.removeEventListener('change', change)
  }, [ratio])
  return ratio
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
