import { keyframeAtOrBefore, MediaReadError, type Track } from './track'

export class Reader {
  private decoder: VideoDecoder
  private buffer: VideoFrame[] = []
  private next = 0
  private error: string | null = null
  private started = false

  private readonly track: Track
  private readonly frameUs: number
  private readonly gopFrames: number

  constructor(track: Track, frameUs: number, gopFrames: number) {
    this.track = track
    this.frameUs = frameUs
    this.gopFrames = gopFrames
    this.decoder = this.makeDecoder()
  }

  private makeDecoder(): VideoDecoder {
    const decoder = new VideoDecoder({
      output: (frame) => {
        this.buffer.push(frame)
      },
      error: (e) => {
        this.error = String(e)
      },
    })
    decoder.configure(this.track.config)
    return decoder
  }

  /** Restart decoding at the last keyframe at or before `us`. */
  private seek(us: number): void {
    if (this.started) {
      this.decoder.close()
      this.decoder = this.makeDecoder()
    }
    this.buffer.forEach((f) => f.close())
    this.buffer = []
    this.next = keyframeAtOrBefore(this.track.samples, us)
    this.started = true
  }

  async frameAt(us: number): Promise<VideoFrame> {
    const half = this.frameUs / 2
    const fed = this.next > 0 ? this.track.samples[this.next - 1]!.timestampUs : -Infinity
    const oldest = this.buffer[0]?.timestamp ?? fed
    if (!this.started || us < oldest - half || us > fed + this.gopFrames * this.frameUs) this.seek(us)
    for (;;) {
      if (this.error) throw new MediaReadError('decode_failed', this.error)
      while (this.buffer.length > 1 && this.buffer[0]!.timestamp < us - half) this.buffer.shift()!.close()
      const hit = this.buffer.find((f) => Math.abs(f.timestamp - us) <= half)
      if (hit) return hit
      if (this.next < this.track.samples.length) {
        let end = this.next + 1
        while (end < this.track.samples.length && !this.track.samples[end]!.isKey) end++
        const chunks = await this.track.chunks(this.next, end)
        for (const chunk of chunks) this.decoder.decode(chunk)
        this.next = end
        await this.decoder.flush()
        if (this.next < this.track.samples.length) {
          // A decoder accepts another batch after flush only at a random-access sample.
          continue
        }
      } else {
        await this.decoder.flush()
        const last = this.buffer.find((f) => Math.abs(f.timestamp - us) <= half)
        if (last) return last
        throw new MediaReadError('decode_failed', `frame at ${us} µs never decoded`)
      }
    }
  }

  close(): void {
    this.buffer.forEach((f) => f.close())
    this.buffer = []
    if (this.decoder.state !== 'closed') this.decoder.close()
  }
}
