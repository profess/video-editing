// Runs one combination (plan 07-0 §2): node driver.mjs --codec h264 --encode e1|e2 --audio a1|a2 [--name x]
import { execFileSync } from 'node:child_process'
import { mkdirSync, rmSync } from 'node:fs'
import { parseArgs } from 'node:util'
import { chromium } from 'playwright'
import { startServer } from './server.mjs'

const { values: opt } = parseArgs({ options: { codec: { type: 'string', default: 'h264' }, encode: { type: 'string', default: 'e1' }, audio: { type: 'string', default: 'a1' }, name: { type: 'string' } } })
const name = opt.name ?? `${opt.codec}-${opt.encode}-${opt.audio}`
const out = '/work/out'
mkdirSync(out, { recursive: true })
for (const f of ['video.h264', 'video.rgba', 'audio.wav']) rmSync(`${out}/${f}`, { force: true })

const server = await startServer()
const browser = await chromium.launch({ executablePath: process.env.CHROMIUM || undefined })
const page = await browser.newPage()
await page.goto('http://localhost:8123/page/index.html')
await page.waitForFunction(() => window.ready)
const t0 = Date.now()
// e1 and e1t render identically in the page (in-page H.264); they differ only in the final mux.
const stats = await page.evaluate((o) => window.render.run(o), { ...opt, encode: opt.encode === 'e2' ? 'e2' : 'e1' })
await browser.close()
server.close()

// Mux: video from the page (H.264 Annex B or raw RGBA), audio from the page (A1) or mixed by FFmpeg (A2).
const m0 = Date.now()
const F = '/work/fixtures'
const videoIn = opt.encode !== 'e2'
  ? ['-r', '30', '-f', 'h264', '-i', `${out}/video.h264`]
  : ['-f', 'rawvideo', '-pix_fmt', 'rgba', '-s', '1920x1080', '-framerate', '30', '-i', `${out}/video.rgba`]
const audioIn = opt.audio === 'a1'
  ? ['-i', `${out}/audio.wav`]
  : ['-ss', '5', '-t', '30', '-i', `${F}/barcode_a.wav`, '-t', '30', '-i', `${F}/barcode_b.wav`, '-ss', '10', '-t', '20', '-i', `${F}/barcode_c.wav`]
const audioMap = opt.audio === 'a1'
  ? ['-map', '1:a']
  : ['-filter_complex', '[1:a][2:a]concat=n=2:v=0:a=1[m];[3:a]volume=0.5,adelay=15000|15000[c];[m][c]amix=inputs=2:normalize=0:duration=first[a]', '-map', '[a]']
// e1: copy the page's stream as is. e1t / e2: one FFmpeg encode to TV-range BT.709 yuv420p.
const tags = ['-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709', '-color_range', 'tv']
const videoCodec =
  opt.encode === 'e1'
    ? ['-c:v', 'copy']
    : [
        '-vf', opt.encode === 'e1t' ? 'scale=in_range=pc:out_range=tv,format=yuv420p' : 'scale=out_color_matrix=bt709:out_range=tv,format=yuv420p',
        '-c:v', 'libx264', '-crf', '18', '-profile:v', 'high', ...tags,
      ]
execFileSync('ffmpeg', ['-v', 'error', '-y', ...videoIn, ...audioIn, '-map', '0:v', ...audioMap, ...videoCodec,
  '-c:a', 'aac', '-b:a', '192k', '-ar', '48000', '-ac', '2', '-t', '60', '-movflags', '+faststart', `${out}/${name}.mp4`], { stdio: 'inherit' })
const muxMs = Date.now() - m0
const total = (Date.now() - t0) / 1000
console.log(JSON.stringify({ name, arch: process.arch, ...stats, muxMs, totalS: total, xRealtime: +(60 / total).toFixed(2) }))
