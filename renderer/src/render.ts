/** One render (plans/07-a2 §2.5): Chromium runs the page; audio arrives first and starts
 * FFmpeg; encoded video is piped into FFmpeg's stdin; the result is uploaded. */
import { spawn, type ChildProcessWithoutNullStreams } from 'node:child_process'
import { createReadStream } from 'node:fs'
import { mkdtemp, readFile, rm, stat, statfs, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { Readable } from 'node:stream'

import { durationFrames } from '@editor/compositor'
import { chromium, type Browser } from 'playwright'

import { codecFor, muxArgs } from './ffmpeg'
import type { RenderRequest } from './validate'

export type Status = 'running' | 'succeeded' | 'failed'

export class RenderFailure extends Error {
  constructor(
    readonly code: string,
    message: string,
  ) {
    super(message)
  }
}

export class Render {
  status: Status = 'running'
  progress = 0
  error: { code: string; message: string } | null = null
  stats: { seconds: number; peak_memory_bytes: number | null } | null = null
  finishedAt: number | null = null
  readonly frames: number
  private dir = ''
  private browser: Browser | null = null
  private ffmpeg: ChildProcessWithoutNullStreams | null = null
  private ffmpegDone: Promise<number> | null = null
  private ffmpegStderr = ''
  private cancelled = false
  private readonly started = Date.now()

  constructor(
    readonly id: string,
    readonly request: RenderRequest,
    private readonly origin: string,
    private readonly minFreeBytes: number,
  ) {
    this.frames = durationFrames(request.document)
  }

  /** What the page needs (GET /job/{id}). */
  job() {
    const { width, height, fps } = this.request.document.settings
    return { renderId: this.id, document: this.request.document, facts: this.request.assets, codec: codecFor(width, height, fps) }
  }

  mediaUrl(assetId: string, kind: 'video' | 'audio'): string | undefined {
    const asset = this.request.assets[assetId]
    return kind === 'video' ? asset?.video_url : asset?.audio_url
  }

  async run(): Promise<void> {
    try {
      this.dir = await mkdtemp(join(tmpdir(), 'render-'))
      const free = await statfs(this.dir)
      if (free.bavail * free.bsize < this.minFreeBytes) throw new RenderFailure('no_space', 'not enough free disk space')
      this.browser = await chromium.launch()
      const page = await this.browser.newPage()
      page.on('console', (m) => console.log(`[page ${this.id}] ${m.text()}`))
      await page.goto(`${this.origin}/page/index.html`)
      await page.waitForFunction(() => window.ready)
      try {
        await page.evaluate((id) => window.renderJob(id), this.id)
      } catch (err) {
        const text = err instanceof Error ? err.message : String(err)
        const match = /(\w+): (.*)/s.exec(text.replace(/^page\.evaluate: (Error: )?/, ''))
        throw new RenderFailure(match?.[1] ?? 'page_error', (match?.[2] ?? text).split('\n')[0]!.slice(0, 300))
      }
      await this.browser.close()
      this.browser = null
      if (!this.ffmpeg) throw new RenderFailure('encode_failed', 'the page produced no audio')
      this.ffmpeg.stdin.end()
      const code = await this.ffmpegDone!
      if (code !== 0) throw new RenderFailure('ffmpeg_failed', this.ffmpegStderr.trim().split('\n').slice(-1)[0] ?? `exit ${code}`)
      await this.upload()
      this.progress = 1
      this.finish('succeeded')
    } catch (err) {
      const failure =
        err instanceof RenderFailure ? err : new RenderFailure('page_error', err instanceof Error ? err.message : String(err))
      this.error = { code: this.cancelled ? 'cancelled' : failure.code, message: failure.message }
      this.finish('failed')
    } finally {
      await this.cleanup()
    }
  }

  /** The page's mixed audio: write it, then start FFmpeg (it needs both inputs up front). */
  async receiveAudio(body: Buffer): Promise<void> {
    const audioPath = join(this.dir, 'audio.wav')
    await writeFile(audioPath, body)
    const { fps } = this.request.document.settings
    this.ffmpeg = spawn('ffmpeg', muxArgs(fps, this.frames, audioPath, join(this.dir, 'out.mp4')))
    this.ffmpeg.stderr.on('data', (d: Buffer) => (this.ffmpegStderr = (this.ffmpegStderr + d.toString()).slice(-4000)))
    this.ffmpegDone = new Promise((resolve) => this.ffmpeg!.on('close', (code) => resolve(code ?? -1)))
    this.progress = 0.05
  }

  /** Encoded H.264 from the page, written to FFmpeg's stdin (resolves once written). */
  async receiveVideo(body: Buffer): Promise<void> {
    if (!this.ffmpeg) throw new RenderFailure('encode_failed', 'video arrived before audio')
    const stdin = this.ffmpeg.stdin
    if (!stdin.write(body)) await new Promise<void>((resolve) => stdin.once('drain', () => resolve()))
  }

  reportFrames(done: number): void {
    this.progress = Math.max(this.progress, 0.05 + (0.9 * done) / this.frames)
  }

  private async upload(): Promise<void> {
    const path = join(this.dir, 'out.mp4')
    const size = (await stat(path)).size
    let response: Response
    try {
      response = await fetch(this.request.output.upload_url, {
        method: 'PUT',
        headers: { 'content-type': 'video/mp4', 'content-length': String(size) },
        body: Readable.toWeb(createReadStream(path)) as ReadableStream,
        duplex: 'half',
      } as RequestInit)
    } catch (err) {
      throw new RenderFailure('upload_failed', err instanceof Error ? err.message : String(err))
    }
    if (!response.ok) throw new RenderFailure('upload_failed', `upload answered ${response.status}`)
  }

  async cancel(): Promise<void> {
    this.cancelled = true
    await this.cleanup()
  }

  private finish(status: Status): void {
    this.status = status
    this.finishedAt = Date.now()
    this.stats = { seconds: (Date.now() - this.started) / 1000, peak_memory_bytes: null }
    readFile('/sys/fs/cgroup/memory.peak', 'utf8')
      .then((text) => this.stats && (this.stats.peak_memory_bytes = Number(text.trim())))
      .catch(() => undefined)
  }

  private async cleanup(): Promise<void> {
    await this.browser?.close().catch(() => undefined)
    this.browser = null
    if (this.ffmpeg && this.ffmpeg.exitCode === null) this.ffmpeg.kill('SIGKILL')
    if (this.dir) await rm(this.dir, { recursive: true, force: true })
  }
}
