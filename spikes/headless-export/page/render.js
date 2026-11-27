// Prototype compositor + encoder for the fixed test document (plan 07-0 §3). Throwaway.
import { demux, log } from '/page/lib.js'

const W = 1920, H = 1080, FPS = 30, FRAMES = 1800
const FRAME_US = 1e6 / FPS

/** The test document, bottom to top. Times in ms; boxes in canvas px. */
const LAYERS = [
  { id: 'A', asset: 'barcode_a', start: 0, end: 30000, sourceIn: 5000, box: [0, 0, W, H], opacity: 1, volume: 1 },
  { id: 'B', asset: 'barcode_b', start: 30000, end: 60000, sourceIn: 0, box: [0, 0, W, H], opacity: 1, volume: 1 },
  { id: 'C', asset: 'barcode_c', start: 15000, end: 35000, sourceIn: 10000, box: [1152, 324, 768, 432], opacity: 0.8, volume: 0.5 },
]
const TEXT = { text: 'SPIKE', start: 0, end: 60000 }

/** sceneAt: active layers at frame n with the source time each must show. */
function sceneAt(n) {
  const t = (n * 1000) / FPS
  return LAYERS.filter((l) => l.start <= t && t < l.end).map((l) => ({ layer: l, sourceUs: Math.round((l.sourceIn + t - l.start) * 1000) }))
}

/** Frame-exact reader over a demuxed track: decodes forward and returns the frame at a timestamp. */
class Reader {
  constructor(track) {
    this.chunks = track.chunks
    this.config = track.config
    this.buffer = []
    this.next = 0
    this.waiter = null
    this.error = null
    this.decoder = new VideoDecoder({
      output: (frame) => { this.buffer.push(frame); this.waiter?.() },
      error: (e) => { this.error = String(e); this.waiter?.() },
    })
    this.decoder.configure(this.config)
    this.started = false
  }

  /** Start decoding at the last keyframe at or before `us`. */
  seekTo(us) {
    let k = 0
    for (let i = 0; i < this.chunks.length; i++) {
      if (this.chunks[i].timestamp > us) break
      if (this.chunks[i].type === 'key') k = i
    }
    this.next = k
    this.started = true
  }

  async frameAt(us) {
    if (!this.started) this.seekTo(us)
    const half = FRAME_US / 2
    for (;;) {
      if (this.error) throw new Error(this.error)
      while (this.buffer.length && this.buffer[0].timestamp < us - half) this.buffer.shift().close()
      const hit = this.buffer.find((f) => Math.abs(f.timestamp - us) <= half)
      if (hit) return hit
      if (this.buffer.length && this.buffer[0].timestamp > us + half) throw new Error(`no frame at ${us} us (next is ${this.buffer[0].timestamp})`)
      if (this.next < this.chunks.length) {
        // Feed a few frames ahead of the target, then wait for output.
        while (this.next < this.chunks.length && this.chunks[this.next].timestamp <= us + 8 * FRAME_US) this.decoder.decode(this.chunks[this.next++])
        await new Promise((resolve) => { this.waiter = resolve; setTimeout(resolve, 50) })
        this.waiter = null
      } else {
        await this.decoder.flush()
        if (!this.buffer.find((f) => Math.abs(f.timestamp - us) <= half)) throw new Error(`frame ${us} us never decoded`)
      }
    }
  }

  close() { this.buffer.forEach((f) => f.close()); this.decoder.close() }
}

/** Sequential binary uploads (append after the first). */
function uploader(name) {
  let first = true
  let chain = Promise.resolve()
  return {
    send(parts) {
      const body = new Blob(parts)
      const url = `/upload/${name}${first ? '' : '?append=1'}`
      first = false
      chain = chain.then(() => fetch(url, { method: 'POST', body }))
      return chain
    },
    done: () => chain,
  }
}

async function renderAudio() {
  const ctx = new OfflineAudioContext(2, (FRAMES / FPS) * 48000, 48000)
  for (const l of LAYERS) {
    const data = await (await fetch(`/fixtures/${l.asset}.wav`)).arrayBuffer()
    const buffer = await ctx.decodeAudioData(data)
    const source = ctx.createBufferSource()
    source.buffer = buffer
    const gain = ctx.createGain()
    gain.gain.value = l.volume
    source.connect(gain).connect(ctx.destination)
    source.start(l.start / 1000, l.sourceIn / 1000, (l.end - l.start) / 1000)
  }
  const mixed = await ctx.startRendering()
  return wav(mixed)
}

/** 32-bit float stereo WAV. */
function wav(buffer) {
  const n = buffer.length, ch = buffer.numberOfChannels
  const out = new DataView(new ArrayBuffer(44 + n * ch * 4))
  const text = (o, s) => [...s].forEach((c, i) => out.setUint8(o + i, c.charCodeAt(0)))
  text(0, 'RIFF'); out.setUint32(4, 36 + n * ch * 4, true); text(8, 'WAVE'); text(12, 'fmt ')
  out.setUint32(16, 16, true); out.setUint16(20, 3, true); out.setUint16(22, ch, true)
  out.setUint32(24, buffer.sampleRate, true); out.setUint32(28, buffer.sampleRate * ch * 4, true)
  out.setUint16(32, ch * 4, true); out.setUint16(34, 32, true); text(36, 'data'); out.setUint32(40, n * ch * 4, true)
  const channels = [...Array(ch)].map((_, c) => buffer.getChannelData(c))
  for (let i = 0, o = 44; i < n; i++) for (let c = 0; c < ch; c++, o += 4) out.setFloat32(o, channels[c][i], true)
  return out.buffer
}

export async function run({ codec, encode, audio }) {
  const t0 = performance.now()
  const readers = {}
  for (const l of LAYERS) readers[l.id] = new Reader(await demux(`/fixtures/${l.asset}.${codec}.mp4`))
  const canvas = new OffscreenCanvas(W, H)
  const ctx = canvas.getContext('2d')
  const video = uploader(encode === 'e1' ? 'video.h264' : 'video.rgba')
  let pending = []
  let encoder = null
  let encoderConfig = null
  if (encode === 'e1') {
    encoderConfig = { codec: 'avc1.640028', width: W, height: H, bitrate: 40e6, framerate: FPS, latencyMode: 'quality', avc: { format: 'annexb' } }
    encoder = new VideoEncoder({
      output: (chunk) => { const b = new Uint8Array(chunk.byteLength); chunk.copyTo(b); pending.push(b) },
      error: (e) => log(`encoder error ${e}`),
    })
    encoder.configure(encoderConfig)
  }

  for (let n = 0; n < FRAMES; n++) {
    ctx.globalAlpha = 1
    ctx.fillStyle = 'black'
    ctx.fillRect(0, 0, W, H)
    for (const { layer, sourceUs } of sceneAt(n)) {
      const frame = await readers[layer.id].frameAt(sourceUs)
      ctx.globalAlpha = layer.opacity
      ctx.drawImage(frame, ...layer.box)
    }
    ctx.globalAlpha = 1
    const t = (n * 1000) / FPS
    if (TEXT.start <= t && t < TEXT.end) {
      ctx.font = '72px "DejaVu Sans", sans-serif'
      ctx.fillStyle = 'white'
      ctx.textAlign = 'center'
      ctx.fillText(TEXT.text, W / 2, H - 60)
    }
    if (encode === 'e1') {
      const frame = new VideoFrame(canvas, { timestamp: Math.round(n * FRAME_US), duration: Math.round(FRAME_US) })
      encoder.encode(frame, { keyFrame: n % FPS === 0 })
      frame.close()
      while (encoder.encodeQueueSize > 4) await new Promise((r) => setTimeout(r, 2))
      if (pending.length >= 30) { const parts = pending; pending = []; await video.send(parts) }
    } else {
      const pixels = ctx.getImageData(0, 0, W, H).data
      await video.send([pixels])
    }
    if (n % 300 === 0) log(`frame ${n} at ${Math.round(performance.now() - t0)} ms`)
  }
  if (encoder) { await encoder.flush(); encoder.close(); if (pending.length) await video.send(pending) }
  await video.done()
  Object.values(readers).forEach((r) => r.close())
  const videoMs = performance.now() - t0

  let audioMs = 0
  if (audio === 'a1') {
    const a0 = performance.now()
    await fetch('/upload/audio.wav', { method: 'POST', body: await renderAudio() })
    audioMs = performance.now() - a0
  }
  return { videoMs: Math.round(videoMs), audioMs: Math.round(audioMs), encoderConfig }
}
