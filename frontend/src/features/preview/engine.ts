import { audioPlan, draw, endMs, SAMPLE_RATE, sceneAt, type ProjectDocument } from '@editor/compositor'

import { useEditorStore } from '@/features/editor/model'
import type { Asset } from '@/shared/api/types'

import { PlaybackClock } from './clock'
import { DecoderFrames, FrameFailure } from './decoderFrames'
import { ElementPool } from './elementPool'
import { previewInput, type Availability } from './facts'
import { previewFrame } from './frames'
import { poolPlan } from './pool'
import { proxyUrl } from './source'
import { stallDecision } from './stall'
import { StagedDraw } from './stagedDraw'

export interface PreviewStatus {
  unavailable: Map<string, Availability>
  buffering: boolean
  approximate: boolean
  error: string | undefined
}

export interface PreviewInputs {
  doc: ProjectDocument
  assets: Asset[] | undefined
  width: number
  height: number
  fontReady: boolean
  soloTrackIds: readonly string[]
}

/** Own the resources for one mounted preview and drive either paused or live frames. */
export class PreviewEngine {
  private inputs: PreviewInputs
  private ready: ReturnType<typeof previewInput>
  private readonly failed = new Set<string>()
  private readonly epochs = new Map<string, number>()
  private readonly surface: StagedDraw
  private readonly host: HTMLDivElement
  private readonly status: (status: PreviewStatus) => void
  private readonly unsubscribe: () => void
  private readonly decoder: DecoderFrames
  private audio:
    { context: AudioContext; master: GainNode; clock: PlaybackClock; pool: ElementPool } | undefined
  private gains = new Map<string, number>()
  private raf = 0
  private playbackSession = 0
  private disposed = false
  private buffering = false
  private approximate = false
  private error: string | undefined
  private stalledAt: number | null = null
  private reseek = false
  private resetDecoder = false

  constructor(
    canvas: HTMLCanvasElement,
    host: HTMLDivElement,
    inputs: PreviewInputs,
    status: (status: PreviewStatus) => void,
  ) {
    this.inputs = inputs
    this.host = host
    this.status = status
    this.ready = previewInput(inputs.doc, inputs.assets, this.failed, inputs.soloTrackIds)
    this.decoder = new DecoderFrames(() => {
      if (!this.approximate) {
        this.approximate = true
        this.report()
      }
    })
    this.surface = new StagedDraw(canvas, (error) => {
      if (error instanceof FrameFailure) this.fail(error.assetId)
      else {
        this.error = 'Preview drawing failed'
        this.report()
      }
    })
    this.unsubscribe = useEditorStore.subscribe((state, before) => {
      if (state.playing !== before.playing) {
        if (state.playing) void this.play()
        else this.pause()
      } else if (state.seekRevision !== before.seekRevision) {
        this.surface.invalidate()
        if (state.playing) {
          this.audio?.clock.start(state.playheadMs)
          this.reseek = true
        } else this.pausedFrame()
      }
    })
    this.refresh()
    if (useEditorStore.getState().playing) void this.play()
    else this.pausedFrame()
  }

  update(inputs: PreviewInputs): void {
    if (this.inputs === inputs) return
    const previous = this.inputs
    this.inputs = inputs
    if (previous.assets !== inputs.assets) {
      const before = new Map(previous.assets?.map((asset) => [asset.id, asset]))
      const after = new Map(inputs.assets?.map((asset) => [asset.id, asset]))
      for (const id of new Set([...before.keys(), ...after.keys()])) {
        const old = before.get(id)
        const asset = after.get(id)
        if (old?.preview_facts !== asset?.preview_facts || old?.media.proxy !== asset?.media.proxy) {
          this.epochs.set(id, (this.epochs.get(id) ?? 0) + 1)
          this.failed.delete(id)
          this.resetDecoder = true
        }
      }
    }
    this.surface.invalidate()
    if (
      previous.doc !== inputs.doc ||
      previous.assets !== inputs.assets ||
      previous.soloTrackIds !== inputs.soloTrackIds
    )
      this.refresh()
    if (!useEditorStore.getState().playing) this.pausedFrame()
  }

  private refresh(): void {
    const old = this.ready.facts
    this.ready = previewInput(this.inputs.doc, this.inputs.assets, this.failed, this.inputs.soloTrackIds)
    for (const id of Object.keys(this.ready.facts)) {
      if (!old[id]) this.audio?.pool.markJoining(id)
    }
    this.gains = new Map(
      audioPlan(this.ready.playableDoc, this.ready.facts).entries.map((entry) => [entry.clipId, entry.gain]),
    )
    this.report()
  }

  private report(): void {
    if (!this.disposed)
      this.status({
        unavailable: this.ready.unavailable,
        buffering: this.buffering,
        approximate: this.approximate,
        error: this.error,
      })
  }

  private fail(assetId: string): void {
    if (this.disposed || this.failed.has(assetId)) return
    this.failed.add(assetId)
    this.surface.invalidate()
    this.refresh()
    if (!useEditorStore.getState().playing) this.pausedFrame()
  }

  private url(id: string): string {
    return `${proxyUrl(id)}?preview=${this.epochs.get(id) ?? 0}`
  }

  private submit(n: number, live?: { pool: ElementPool; overflow: ReadonlySet<string> }): void {
    const { doc, width, height, fontReady } = this.inputs
    const { width: projectWidth, height: projectHeight } = doc.settings
    const { playableDoc, facts } = this.ready
    const layers = (n < 0 ? [] : sceneAt(playableDoc, n, facts)).filter(
      (layer) => layer.kind !== 'text' || fontReady,
    )
    const urls = new Map(
      layers.flatMap((layer) => (layer.kind === 'video' ? [[layer.assetId, this.url(layer.assetId)]] : [])),
    )
    const frames = new Map<string, CanvasImageSource>()
    const visible = layers.filter((layer) => {
      if (!live || layer.kind === 'text') return true
      const frame = live.pool.frame(layer, live.overflow)
      if (!frame) return false
      frames.set(layer.clipId, frame)
      return true
    })
    this.surface.submit(
      {
        frame: n,
        width,
        height,
        paint: async (ctx) => {
          if (this.resetDecoder) {
            this.decoder.close()
            this.resetDecoder = false
          }
          try {
            ctx.setTransform(width / projectWidth, 0, 0, height / projectHeight, 0, 0)
            await draw(
              visible,
              {
                frame: (layer) =>
                  live
                    ? Promise.resolve(frames.get(layer.clipId)!)
                    : this.decoder.frame(layer, facts, urls.get(layer.assetId)!),
              },
              ctx,
              projectWidth,
              projectHeight,
            )
          } finally {
            if (this.disposed) this.decoder.close()
            else if (!live)
              this.decoder.retain(
                new Set(visible.flatMap((layer) => (layer.kind === 'video' ? [layer.clipId] : []))),
              )
          }
        },
      },
      !live,
    )
  }

  private pausedFrame(): void {
    this.submit(previewFrame(this.inputs.doc, useEditorStore.getState().playheadMs))
  }

  private async play(): Promise<void> {
    const session = ++this.playbackSession
    this.surface.invalidate()
    try {
      if (!this.audio) {
        const context = new AudioContext({ sampleRate: SAMPLE_RATE })
        const master = context.createGain()
        master.connect(context.destination)
        const clock = new PlaybackClock(() => context.currentTime * 1000)
        this.audio = {
          context,
          master,
          clock,
          pool: new ElementPool(this.host, context, master, (id) => this.fail(id)),
        }
      }
      const { context, clock } = this.audio
      await context.resume()
      if (session !== this.playbackSession || this.disposed || !useEditorStore.getState().playing) return
      clock.start(useEditorStore.getState().playheadMs)
      clock.hold()
      this.buffering = true
      this.raf = requestAnimationFrame(this.tick)
    } catch {
      if (session !== this.playbackSession) return
      this.error = 'Preview audio could not start'
      this.report()
      useEditorStore.getState().setPlaying(false)
    }
  }

  private tick = (now: number): void => {
    const audio = this.audio
    if (!audio || !useEditorStore.getState().playing || this.disposed) return
    const { clock, master, pool } = audio
    const { doc } = this.inputs
    const ms = clock.ms()
    if (ms >= endMs(doc)) {
      useEditorStore.getState().advancePlayback(endMs(doc))
      useEditorStore.getState().setPlaying(false)
      return
    }
    const n = previewFrame(doc, ms)
    const plan = poolPlan(this.ready.playableDoc, n, ms)
    pool.sync(plan.slots, (id) => this.url(id), this.reseek)
    this.reseek = false
    const stall = stallDecision(pool.readiness(), this.stalledAt, now)
    this.stalledAt = stall.stalledSinceMs
    if (stall.hold && !this.buffering) {
      clock.hold()
      this.buffering = true
      this.report()
    } else if (stall.stalledSinceMs === null && this.buffering) {
      pool.sync(plan.slots, (id) => this.url(id), true)
      clock.resume()
      this.buffering = false
      this.report()
    }
    master.gain.value = this.buffering ? 0 : 1
    pool.run(this.gains, n, this.buffering)
    this.submit(n, { pool, overflow: plan.overflow })
    useEditorStore.getState().advancePlayback(ms)
    this.raf = requestAnimationFrame(this.tick)
  }

  private pause(): void {
    this.playbackSession++
    cancelAnimationFrame(this.raf)
    this.surface.invalidate()
    this.audio?.pool.pauseAll()
    if (this.audio) this.audio.master.gain.value = 0
    this.buffering = false
    this.stalledAt = null
    this.report()
    this.pausedFrame()
  }

  close(): void {
    this.playbackSession++
    this.disposed = true
    this.unsubscribe()
    cancelAnimationFrame(this.raf)
    this.surface.invalidate()
    this.audio?.pool.close()
    void this.audio?.context.close()
    // A frame already borrowed by a paint is released in that paint's finally.
    this.surface.whenIdle(() => this.decoder.close())
  }
}
