import type { VideoLayer } from '@editor/compositor'

import { FrameFailure } from './decoderFrames'
import { driftAction } from './drift'
import type { Slot } from './pool'
import { HAVE_FUTURE_DATA } from './stall'

interface ElementSlot {
  plan: Slot
  element: HTMLMediaElement
  source: MediaElementAudioSourceNode
  gain: GainNode
  url: string
  requestedPlay: boolean
  joining: boolean
  frameTime: number | null
  held: HTMLCanvasElement | null
  callback: number | null
}

/** Keep media elements and their audio nodes together for their entire lifetime. */
export class ElementPool {
  private readonly entries = new Map<string, ElementSlot>()
  private readonly host: HTMLDivElement
  private readonly context: AudioContext
  private readonly master: GainNode
  private readonly fail: (id: string) => void
  private readonly overflowImage = document.createElement('canvas')
  private readonly joining = new Set<string>()

  constructor(host: HTMLDivElement, context: AudioContext, master: GainNode, fail: (id: string) => void) {
    this.host = host
    this.context = context
    this.master = master
    this.fail = fail
    this.overflowImage.width = 320
    this.overflowImage.height = 180
    const ctx = this.overflowImage.getContext('2d')
    if (ctx) {
      ctx.fillStyle = '#262626'
      ctx.fillRect(0, 0, 320, 180)
      ctx.fillStyle = 'white'
      ctx.font = "16px 'DejaVu Sans', sans-serif"
      ctx.textAlign = 'center'
      ctx.fillText('Too many layers to play live', 160, 90)
    }
  }

  markJoining(assetId: string): void {
    this.joining.add(assetId)
  }

  sync(slots: Slot[], urlFor: (id: string) => string, seek: boolean): void {
    const keys = new Set(slots.map((slot) => slot.key))
    for (const [key, entry] of this.entries) {
      if (!keys.has(key)) this.remove(key, entry)
    }
    for (const slot of slots) {
      const url = urlFor(slot.assetId)
      let entry = this.entries.get(slot.key)
      if (entry && entry.url !== url) {
        this.remove(slot.key, entry)
        entry = undefined
      }
      if (!entry) {
        entry = this.create(slot, url)
        this.seek(entry)
      } else {
        const promoted = slot.active && !entry.plan.active
        entry.plan = slot
        if (seek || promoted) this.seek(entry)
      }
    }
  }

  private create(plan: Slot, url: string): ElementSlot {
    const element = document.createElement(plan.element)
    if (element instanceof HTMLVideoElement) element.playsInline = true
    element.preload = 'auto'
    element.style.cssText = 'position:absolute;width:1px;height:1px;opacity:0;pointer-events:none'
    element.setAttribute('aria-hidden', 'true')
    const source = this.context.createMediaElementSource(element)
    const gain = this.context.createGain()
    gain.gain.value = 0
    source.connect(gain).connect(this.master)
    const entry: ElementSlot = {
      plan,
      element,
      source,
      gain,
      url,
      requestedPlay: false,
      joining: this.joining.delete(plan.assetId) && plan.active,
      frameTime: null,
      held: null,
      callback: null,
    }
    element.addEventListener('error', () => {
      if (this.entries.get(plan.key) === entry) this.fail(plan.assetId)
    })
    this.entries.set(plan.key, entry)
    element.src = url
    this.host.append(element)
    if (element instanceof HTMLVideoElement && typeof element.requestVideoFrameCallback === 'function') {
      const trackFrame: VideoFrameRequestCallback = (_now, metadata) => {
        entry.frameTime = metadata.mediaTime * 1000
        entry.callback = element.requestVideoFrameCallback(trackFrame)
      }
      entry.callback = element.requestVideoFrameCallback(trackFrame)
    }
    return entry
  }

  private seek(entry: ElementSlot): void {
    const { element } = entry
    const time = entry.plan.seekMs / 1000
    if (Math.abs(time - element.currentTime) < 0.001) return
    if (
      element instanceof HTMLVideoElement &&
      element.readyState >= 2 &&
      element.videoWidth &&
      !element.seeking
    ) {
      const held = document.createElement('canvas')
      held.width = element.videoWidth
      held.height = element.videoHeight
      held.getContext('2d')?.drawImage(element, 0, 0)
      entry.held = held
    }
    element.currentTime = time
  }

  /**
   * Ready states of the elements that can hold the clock: active, not joining late, and not
   * exhausted (an element that ended early never buffers or restarts on a tick).
   */
  readiness(): number[] {
    return [...this.entries.values()]
      .filter(({ plan, joining, element }) => plan.active && !joining && !element.ended)
      .map(({ element }) => element.readyState)
  }

  run(gains: ReadonlyMap<string, number>, n: number, held: boolean): void {
    for (const entry of this.entries.values()) {
      const { element, plan } = entry
      if (held || !plan.active || element.ended) {
        this.pause(entry)
        continue
      }
      if (entry.joining) {
        if (element.readyState < HAVE_FUTURE_DATA || element.seeking) continue
        this.seek(entry)
        entry.joining = false
      }
      if (
        entry.requestedPlay &&
        driftAction(plan.seekMs, entry.frameTime ?? element.currentTime * 1000, element.seeking) === 'reseek'
      ) {
        this.seek(entry)
      }
      entry.gain.gain.value = gains.get(plan.clipId) ?? 0
      if (!entry.requestedPlay) {
        entry.requestedPlay = true
        void element.play().catch(() => {
          if (this.entries.get(plan.key) === entry && entry.requestedPlay && entry.plan.startFrame <= n)
            this.fail(plan.assetId)
        })
      }
    }
  }

  private pause(entry: ElementSlot): void {
    entry.requestedPlay = false
    entry.element.pause()
    entry.gain.gain.value = 0
  }

  pauseAll(): void {
    for (const entry of this.entries.values()) this.pause(entry)
  }

  frame(layer: VideoLayer, overflow: ReadonlySet<string>): CanvasImageSource | null {
    if (overflow.has(layer.clipId)) return this.overflowImage
    const entry = [...this.entries.values()].find(
      (item) => item.plan.clipId === layer.clipId && item.plan.active,
    )
    if (!entry) return null
    const { element, held } = entry
    if (!(element instanceof HTMLVideoElement))
      throw new FrameFailure(layer.assetId, 'Missing active video element')
    if (element.seeking && held) return held
    if (element.readyState < 2) return held
    return element
  }

  private remove(key: string, entry: ElementSlot): void {
    this.entries.delete(key)
    this.pause(entry)
    if (entry.callback !== null && entry.element instanceof HTMLVideoElement) {
      entry.element.cancelVideoFrameCallback(entry.callback)
    }
    entry.source.disconnect()
    entry.gain.disconnect()
    entry.element.removeAttribute('src')
    entry.element.load()
    entry.element.remove()
  }

  close(): void {
    for (const [key, entry] of this.entries) this.remove(key, entry)
  }
}
