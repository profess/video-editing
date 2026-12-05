/** The render page (plans/07-a2 §2.5): mixes the audio, then draws, encodes and streams every
 * output frame. Talks only to its own origin (the renderer's server). */
import {
  audioPlan,
  draw,
  loadFont,
  durationFrames,
  sceneAt,
  SAMPLE_RATE,
  type Facts,
  type FrameSource,
  type ProjectDocument,
  type VideoLayer,
} from '@editor/compositor'

import { demuxRanged, Reader, MediaReadError, type Track } from '@editor/compositor/media'

class RenderPageError extends Error {
  constructor(readonly code: string, message: string) { super(message) }
}

interface Job {
  renderId: string
  document: ProjectDocument
  facts: Facts
  codec: string
}

declare global {
  interface Window {
    ready: boolean
    renderJob: (renderId: string) => Promise<{ frames: number }>
  }
}

const post = (path: string, body: BodyInit) => fetch(path, { method: 'POST', body })

/** 32-bit float stereo WAV (phase 0's format; no clipping before the AAC encoder). */
function wav(buffer: AudioBuffer): ArrayBuffer {
  const n = buffer.length
  const ch = buffer.numberOfChannels
  const out = new DataView(new ArrayBuffer(44 + n * ch * 4))
  const text = (o: number, s: string) => [...s].forEach((c, i) => out.setUint8(o + i, c.charCodeAt(0)))
  text(0, 'RIFF')
  out.setUint32(4, 36 + n * ch * 4, true)
  text(8, 'WAVE')
  text(12, 'fmt ')
  out.setUint32(16, 16, true)
  out.setUint16(20, 3, true)
  out.setUint16(22, ch, true)
  out.setUint32(24, buffer.sampleRate, true)
  out.setUint32(28, buffer.sampleRate * ch * 4, true)
  out.setUint16(32, ch * 4, true)
  out.setUint16(34, 32, true)
  text(36, 'data')
  out.setUint32(40, n * ch * 4, true)
  const channels = [...Array(ch).keys()].map((c) => buffer.getChannelData(c))
  for (let i = 0, o = 44; i < n; i++) for (let c = 0; c < ch; c++, o += 4) out.setFloat32(o, channels[c]![i]!, true)
  return out.buffer
}

async function renderAudio(job: Job): Promise<void> {
  const plan = audioPlan(job.document, job.facts)
  const ctx = new OfflineAudioContext(2, plan.totalSamples, SAMPLE_RATE)
  const buffers = new Map<string, AudioBuffer>()
  for (const entry of plan.entries) {
    if (!buffers.has(entry.assetId)) {
      const response = await fetch(`/media/${job.renderId}/${entry.assetId}/audio`)
      if (!response.ok) throw new RenderPageError('media_unavailable', `audio of ${entry.assetId}: ${response.status}`)
      buffers.set(entry.assetId, await ctx.decodeAudioData(await response.arrayBuffer()))
    }
    const source = ctx.createBufferSource()
    source.buffer = buffers.get(entry.assetId)!
    const gain = ctx.createGain()
    gain.gain.value = entry.gain
    source.connect(gain).connect(ctx.destination)
    source.start(entry.startSample / SAMPLE_RATE, entry.sourceStartSample / SAMPLE_RATE, entry.lengthSamples / SAMPLE_RATE)
  }
  const mixed = await ctx.startRendering()
  const response = await post(`/upload/${job.renderId}/audio`, wav(mixed))
  if (!response.ok) throw new RenderPageError('encode_failed', `audio upload: ${response.status}`)
}

/** One decoder per clip (never per asset), demuxed media shared per asset. */
class ClipFrames implements FrameSource {
  private tracks = new Map<string, Promise<Track>>()
  private readers = new Map<string, Reader>()

  constructor(private readonly job: Job) {}

  async frame(layer: VideoLayer): Promise<VideoFrame> {
    try {
      const facts = this.job.facts[layer.assetId]!
      let reader = this.readers.get(layer.clipId)
      if (!reader) {
        let track = this.tracks.get(layer.assetId)
        if (!track) {
          track = demuxRanged(`/media/${this.job.renderId}/${layer.assetId}/video`)
          this.tracks.set(layer.assetId, track)
        }
        const frameUs = (1e6 * facts.rate_den) / facts.rate_num
        reader = new Reader(await track, frameUs, Math.max(1, Math.round(facts.rate_num / facts.rate_den)))
        this.readers.set(layer.clipId, reader)
      }
      const us = Math.round((layer.sourceFrame * 1e6 * facts.rate_den) / facts.rate_num)
      return await reader.frameAt(us)
    } catch (error) {
      if (error instanceof MediaReadError) throw error
      throw new MediaReadError('decode_failed', error instanceof Error ? error.message : String(error))
    }
  }

  retain(activeClipIds: ReadonlySet<string>): void {
    for (const [clipId, reader] of this.readers) {
      if (activeClipIds.has(clipId)) continue
      reader.close()
      this.readers.delete(clipId)
    }
  }

  close(): void {
    this.retain(new Set())
  }
}

async function renderVideo(job: Job): Promise<number> {
  const { width: W, height: H, fps } = job.document.settings
  const total = durationFrames(job.document)
  const canvas = new OffscreenCanvas(W, H)
  const ctx = canvas.getContext('2d')!
  const frames = new ClipFrames(job)
  let pending: Uint8Array[] = []
  let encoderError: string | null = null
  const config: VideoEncoderConfig = {
    codec: job.codec,
    width: W,
    height: H,
    bitrate: 40e6,
    framerate: fps,
    latencyMode: 'quality',
    avc: { format: 'annexb' },
  }
  const support = await VideoEncoder.isConfigSupported(config)
  if (!support.supported) throw new RenderPageError('encode_failed', `encoder does not support ${job.codec} ${W}x${H}@${fps}`)
  const encoder = new VideoEncoder({
    output: (chunk) => {
      const bytes = new Uint8Array(chunk.byteLength)
      chunk.copyTo(bytes)
      pending.push(bytes)
    },
    error: (e) => (encoderError = String(e)),
  })
  encoder.configure(config)
  const flush = async () => {
    if (pending.length === 0) return
    const parts = pending
    pending = []
    const response = await post(`/upload/${job.renderId}/video`, new Blob(parts as BlobPart[]))
    if (!response.ok) throw new RenderPageError('encode_failed', `video upload: ${response.status}`)
  }
  try {
    for (let n = 0; n < total; n++) {
      const scene = sceneAt(job.document, n, job.facts)
      frames.retain(new Set(scene.flatMap((layer) => layer.kind === 'video' ? [layer.clipId] : [])))
      await draw(scene, frames, ctx, W, H)
      const frame = new VideoFrame(canvas, { timestamp: Math.round((n * 1e6) / fps), duration: Math.round(1e6 / fps) })
      encoder.encode(frame, { keyFrame: n % fps === 0 })
      frame.close()
      if (encoderError) throw new RenderPageError('encode_failed', encoderError)
      while (encoder.encodeQueueSize > 4) await new Promise((r) => setTimeout(r, 2))
      if (pending.length >= 30) {
        await flush()
        await post(`/progress/${job.renderId}`, String(n + 1))
      }
    }
    await encoder.flush()
    if (encoderError) throw new RenderPageError('encode_failed', encoderError)
    await flush()
  } finally {
    frames.close()
    if (encoder.state !== 'closed') encoder.close()
  }
  return total
}

window.renderJob = async (renderId: string) => {
  try {
    const job = (await (await fetch(`/job/${renderId}`)).json()) as Job
    await loadFont('/fonts/DejaVuSans.ttf')
    await renderAudio(job)
    await post(`/progress/${renderId}`, 'audio')
    return { frames: await renderVideo(job) }
  } catch (err) {
    const code = err instanceof RenderPageError || err instanceof MediaReadError ? err.code : 'page_error'
    throw new Error(`${code}: ${err instanceof Error ? err.message : String(err)}`)
  }
}
window.ready = true
