// C4: which intermediate codecs decode in this headless Chromium, and which encoders exist.
import { chromium } from 'playwright'
import { startServer } from './server.mjs'

const executablePath = process.env.CHROMIUM || undefined // e.g. /usr/bin/chromium for Debian's build
const server = await startServer()
const browser = await chromium.launch({ executablePath, args: ['--autoplay-policy=no-user-gesture-required'] })
const page = await browser.newPage()
await page.goto('http://localhost:8123/page/index.html')
await page.waitForFunction(() => window.ready)
const result = await page.evaluate(async () => {
  const out = { userAgent: navigator.userAgent, decode: {}, encode: {}, audio: {} }
  for (const codec of ['h264', 'vp9', 'av1']) {
    try {
      const track = await window.lib.demux(`/fixtures/barcode_a.${codec}.mp4`)
      out.decode[codec] = { codec: track.codec, ...(await window.lib.decodeAll(track)) }
    } catch (e) {
      out.decode[codec] = { error: String(e) }
    }
  }
  const encoders = { 'h264 high': 'avc1.640028', 'h264 baseline': 'avc1.42E028', vp9: 'vp09.00.40.08', av1: 'av01.0.08M.08' }
  for (const [name, codec] of Object.entries(encoders)) {
    const s = await VideoEncoder.isConfigSupported({ codec, width: 1920, height: 1080, bitrate: 20e6, framerate: 30 })
    out.encode[name] = s.supported
  }
  for (const [name, codec] of Object.entries({ aac: 'mp4a.40.2', opus: 'opus' })) {
    const s = await AudioDecoder.isConfigSupported({ codec, sampleRate: 48000, numberOfChannels: 2 })
    out.audio[name] = s.supported
  }
  return out
})
console.log(JSON.stringify(result, null, 1))
await browser.close()
server.close()
