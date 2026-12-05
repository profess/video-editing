/**
 * Integration of the playback engine with fake browser media (spec 07-a4 §5 V10): a fake
 * AudioContext clock, fake media elements whose readiness and EOF the test controls, and manual
 * animation frames. Checks that scene, pool, and gain agree at a 60 fps cut, that a stalled
 * element holds the clock (and releases it at the held time), and that an element exhausted just
 * before a cut neither buffers nor restarts.
 */
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'

import { useEditorStore } from '@/features/editor/model'
import { asset, project, s } from '@/test/builders'

import { PreviewEngine, type PreviewStatus } from './engine'

interface FakeMedia {
  readyState: number
  ended: boolean
  currentTime: number
  seeks: number[]
  plays: number
  playing: boolean
}

const media = new Map<HTMLMediaElement, FakeMedia>()
const state = (element: HTMLMediaElement): FakeMedia => {
  let entry = media.get(element)
  if (!entry) {
    entry = { readyState: 0, ended: false, currentTime: 0, seeks: [], plays: 0, playing: false }
    media.set(element, entry)
  }
  return entry
}

interface FakeNode {
  gain: { value: number }
  connect: (node: FakeNode) => FakeNode
  disconnect: () => void
}

class FakeAudioContext {
  static current: FakeAudioContext
  currentTime = 0
  state = 'suspended'
  readonly destination = {}
  readonly gains: FakeNode[] = []
  readonly elementGain = new Map<HTMLMediaElement, FakeNode>()

  constructor() {
    FakeAudioContext.current = this
  }

  async resume() {
    this.state = 'running'
  }

  async close() {
    this.state = 'closed'
  }

  createGain(): FakeNode {
    const node: FakeNode = { gain: { value: 1 }, connect: (next) => next, disconnect: () => {} }
    this.gains.push(node)
    return node
  }

  createMediaElementSource(element: HTMLMediaElement): FakeNode {
    return {
      gain: { value: 1 },
      connect: (next) => {
        this.elementGain.set(element, next)
        return next
      },
      disconnect: () => {},
    }
  }
}

const MEDIA_PROPERTIES = ['readyState', 'ended', 'seeking', 'currentTime', 'play', 'pause', 'load'] as const
const saved = new Map<string, PropertyDescriptor | undefined>()
let frames: FrameRequestCallback[] = []
const drawn: unknown[] = []

beforeEach(() => {
  const proto = HTMLMediaElement.prototype
  for (const key of MEDIA_PROPERTIES) saved.set(key, Object.getOwnPropertyDescriptor(proto, key))
  Object.defineProperties(proto, {
    readyState: {
      configurable: true,
      get: function (this: HTMLMediaElement) {
        return state(this).readyState
      },
    },
    ended: {
      configurable: true,
      get: function (this: HTMLMediaElement) {
        return state(this).ended
      },
    },
    seeking: { configurable: true, get: () => false },
    currentTime: {
      configurable: true,
      get: function (this: HTMLMediaElement) {
        return state(this).currentTime
      },
      set: function (this: HTMLMediaElement, value: number) {
        const entry = state(this)
        entry.currentTime = value
        entry.seeks.push(value)
        queueMicrotask(() => this.dispatchEvent(new Event('seeked')))
      },
    },
    play: {
      configurable: true,
      value: function (this: HTMLMediaElement) {
        const entry = state(this)
        entry.plays++
        entry.playing = true
        return Promise.resolve()
      },
    },
    pause: {
      configurable: true,
      value: function (this: HTMLMediaElement) {
        state(this).playing = false
      },
    },
    load: { configurable: true, value: () => {} },
  })
  const context = new Proxy(
    { drawImage: (image: unknown) => drawn.push(image) },
    {
      get: (target, key) => (key in target ? target[key as keyof typeof target] : () => undefined),
      set: () => true,
    },
  )
  vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(
    context as unknown as CanvasRenderingContext2D,
  )
  vi.stubGlobal('AudioContext', FakeAudioContext)
  vi.stubGlobal('requestAnimationFrame', (callback: FrameRequestCallback) => frames.push(callback))
  vi.stubGlobal('cancelAnimationFrame', () => {
    frames = []
  })
})

afterEach(() => {
  const proto = HTMLMediaElement.prototype
  for (const [key, descriptor] of saved) {
    if (descriptor) Object.defineProperty(proto, key, descriptor)
    else delete (proto as unknown as Record<string, unknown>)[key]
  }
  media.clear()
  drawn.length = 0
  frames = []
  vi.unstubAllGlobals()
  vi.restoreAllMocks()
})

const settle = () => new Promise<void>((resolve) => setTimeout(resolve, 0))

const facts = {
  has_video: true,
  has_audio: true,
  rate_num: 60,
  rate_den: 1,
  frame_count: 120,
  width: 960,
  height: 540,
}

const ready = (id: string) => asset(id, s(2), { preview_facts: facts })
const audio = () => FakeAudioContext.current

/** Two visually distinct 1 s clips (different assets) with a cut at 1,000 ms, 60 fps. */
function mount() {
  const { doc, assets } = project({ width: 960, height: 540, fps: 60 })
    .clip('first', ready('a'), { src: [0, s(1)] })
    .clip('second', ready('b'), { src: [0, s(1)] })
    .build()
  const canvas = document.createElement('canvas')
  const host = document.createElement('div')
  let status: PreviewStatus | undefined
  const engine = new PreviewEngine(
    canvas,
    host,
    { doc, assets, width: 960, height: 540, soloTrackIds: [], fontReady: true },
    (next) => {
      status = next
    },
  )
  const element = (assetId: string) =>
    [...host.querySelectorAll('video')].find((video) => video.src.includes(`/assets/${assetId}/proxy`))
  return {
    engine,
    canvas,
    element,
    status: () => status,
    gainOf: (assetId: string) => audio().elementGain.get(element(assetId)!)?.gain.value,
    master: () => audio().gains[0]!.gain.value,
    /** Advance the audio clock to `contextMs` and run one animation frame at `now`. */
    async tick(contextMs: number, now: number) {
      audio().currentTime = contextMs / 1000
      const pending = frames
      frames = []
      for (const callback of pending) callback(now)
      await settle()
    },
  }
}

const playheadMs = () => useEditorStore.getState().playheadMs

describe('preview engine playback', () => {
  it('cuts, buffers, and passes an early EOF on one clock', async () => {
    const preview = mount()
    useEditorStore.getState().setPlaying(true)
    await settle()

    // Startup: the clock holds until the active element can play.
    await preview.tick(0, 0)
    const first = preview.element('a')!
    expect(preview.element('b')).toBeDefined() // the next clip is preloaded
    expect(preview.master()).toBe(0)
    expect(state(first).playing).toBe(false)
    for (const element of media.keys()) state(element).readyState = 4
    await preview.tick(0, 16)
    expect(preview.status()?.buffering).toBe(false)
    expect(state(first).playing).toBe(true)
    expect(preview.gainOf('a')).toBe(1)
    expect(preview.gainOf('b')).toBe(0)
    expect(state(preview.element('b')!).playing).toBe(false)

    // A stall shorter than 100 ms does not hold; a longer one freezes the clock and mutes.
    state(first).currentTime = 0.6
    state(first).readyState = 2
    await preview.tick(600, 100)
    expect(playheadMs()).toBe(600)
    await preview.tick(600, 150)
    expect(preview.status()?.buffering).toBe(false)
    await preview.tick(600, 250)
    expect(preview.status()?.buffering).toBe(true)
    expect(preview.master()).toBe(0)
    expect(state(first).playing).toBe(false)
    await preview.tick(1500, 300)
    expect(playheadMs()).toBe(600) // held while buffering

    // Release: elements align to the held time (not 0) and the clock resumes from it.
    Object.assign(state(first), { readyState: 4, currentTime: 0.3 })
    await preview.tick(1500, 316)
    expect(preview.status()?.buffering).toBe(false)
    expect(preview.master()).toBe(1)
    expect(state(first).seeks.at(-1)).toBeCloseTo(0.6)
    expect(state(first).playing).toBe(true)
    expect(playheadMs()).toBe(600)

    // The proxy ends 200 ms early (at 800 ms, before the cut): no buffering hold, no re-seek, no restart.
    const plays = state(first).plays
    const seeks = state(first).seeks.length
    Object.assign(state(first), { ended: true, readyState: 1, currentTime: 0.8, playing: false })
    await preview.tick(1800, 400)
    await preview.tick(1850, 600)
    expect(preview.status()?.buffering).toBe(false)
    expect(playheadMs()).toBe(950)
    expect(state(first).plays).toBe(plays)
    expect(state(first).seeks.length).toBe(seeks)
    expect(state(first).currentTime).toBe(0.8)

    // 992 ms is output frame 60: scene, pool, and gain all select the second clip.
    const second = preview.element('b')!
    drawn.length = 0
    await preview.tick(1892, 616)
    expect(preview.canvas.dataset.frame).toBe('60')
    expect(drawn).toContain(second)
    expect(drawn).not.toContain(first)
    expect(state(second).playing).toBe(true)
    expect(preview.gainOf('b')).toBe(1)
    expect(state(second).seeks.at(-1) ?? 0).toBe(0) // enters at its source in-point
    expect(first.isConnected).toBe(false) // the exhausted element left the pool

    // The end stops playback at the document end.
    await preview.tick(2900, 700)
    expect(useEditorStore.getState().playing).toBe(false)
    expect(playheadMs()).toBe(2000)
    preview.engine.close()
  })

  it('mutes the master and pauses elements on Pause', async () => {
    const preview = mount()
    useEditorStore.getState().setPlaying(true)
    await settle()
    await preview.tick(0, 0)
    for (const element of media.keys()) state(element).readyState = 4
    await preview.tick(0, 16)
    await preview.tick(300, 32)
    expect(preview.master()).toBe(1)
    useEditorStore.getState().setPlaying(false)
    await settle()
    expect(preview.master()).toBe(0)
    expect(preview.gainOf('a')).toBe(0)
    expect([...media.values()].some((entry) => entry.playing)).toBe(false)
    preview.engine.close()
  })
})
