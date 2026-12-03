/** Frame-exact decoding of one intermediate for one clip (phase 0's Reader, plus re-seeking:
 * plans/07-a2 §2.5). The reader owns its VideoFrames and closes them. */
import { createFile, DataStream, type MP4Sample } from 'mp4box'

export interface Track {
  config: VideoDecoderConfig
  chunks: EncodedVideoChunk[]
}

/** Demux the first video track of a whole MP4 into decoder config + chunks. */
export async function demux(url: string): Promise<Track> {
  const response = await fetch(url)
  if (!response.ok) throw new RenderPageError('media_unavailable', `GET ${url} answered ${response.status}`)
  const buffer = (await response.arrayBuffer()) as ArrayBuffer & { fileStart?: number }
  return new Promise((resolve, reject) => {
    const file = createFile()
    const samples: MP4Sample[] = []
    let trackId = 0
    let codec = ''
    let size = { width: 0, height: 0 }
    file.onError = (e) => reject(new RenderPageError('decode_failed', `mp4box: ${e}`))
    file.onReady = (info) => {
      const track = info.videoTracks[0]
      if (!track) return reject(new RenderPageError('decode_failed', 'no video track'))
      trackId = track.id
      codec = track.codec
      size = track.video
      file.setExtractionOptions(track.id, null, { nbSamples: Infinity })
      file.start()
    }
    file.onSamples = (_id, _user, batch) => samples.push(...batch)
    buffer.fileStart = 0
    file.appendBuffer(buffer)
    file.flush()
    const entry = file.getTrackById(trackId).mdia.minf.stbl.stsd.entries[0]
    let description: Uint8Array | undefined
    if (entry?.avcC) {
      const stream = new DataStream(undefined, 0, DataStream.BIG_ENDIAN)
      entry.avcC.write(stream)
      description = new Uint8Array(stream.buffer, 8) // skip the box header
    }
    const chunks = samples.map(
      (s) =>
        new EncodedVideoChunk({
          type: s.is_sync ? 'key' : 'delta',
          timestamp: Math.round((s.cts * 1e6) / s.timescale),
          duration: Math.round((s.duration * 1e6) / s.timescale),
          data: s.data,
        }),
    )
    resolve({ config: { codec, codedWidth: size.width, codedHeight: size.height, ...(description ? { description } : {}) }, chunks })
  })
}

export class RenderPageError extends Error {
  constructor(
    readonly code: string,
    message: string,
  ) {
    super(message)
  }
}

export class Reader {
  private decoder: VideoDecoder
  private buffer: VideoFrame[] = []
  private next = 0
  private error: string | null = null
  private waiter: (() => void) | null = null
  private started = false

  constructor(
    private readonly track: Track,
    private readonly frameUs: number,
    private readonly gopFrames: number,
  ) {
    this.decoder = this.makeDecoder()
  }

  private makeDecoder(): VideoDecoder {
    const decoder = new VideoDecoder({
      output: (frame) => {
        this.buffer.push(frame)
        this.waiter?.()
      },
      error: (e) => {
        this.error = String(e)
        this.waiter?.()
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
    let key = 0
    for (let i = 0; i < this.track.chunks.length; i++) {
      const chunk = this.track.chunks[i]!
      if (chunk.timestamp > us) break
      if (chunk.type === 'key') key = i
    }
    this.next = key
    this.started = true
  }

  async frameAt(us: number): Promise<VideoFrame> {
    const half = this.frameUs / 2
    const fed = this.next > 0 ? this.track.chunks[this.next - 1]!.timestamp : -Infinity
    const oldest = this.buffer[0]?.timestamp ?? fed
    if (!this.started || us < oldest - half || us > fed + this.gopFrames * this.frameUs) this.seek(us)
    for (;;) {
      if (this.error) throw new RenderPageError('decode_failed', this.error)
      while (this.buffer.length > 1 && this.buffer[0]!.timestamp < us - half) this.buffer.shift()!.close()
      const hit = this.buffer.find((f) => Math.abs(f.timestamp - us) <= half)
      if (hit) return hit
      if (this.next < this.track.chunks.length) {
        while (this.next < this.track.chunks.length && this.track.chunks[this.next]!.timestamp <= us + 8 * this.frameUs) {
          this.decoder.decode(this.track.chunks[this.next++]!)
        }
        if (this.next < this.track.chunks.length && this.decoder.decodeQueueSize === 0 && this.buffer.length === 0) {
          this.decoder.decode(this.track.chunks[this.next++]!)
        }
        await new Promise<void>((resolve) => {
          this.waiter = resolve
          setTimeout(resolve, 50)
        })
        this.waiter = null
      } else {
        await this.decoder.flush()
        const last = this.buffer.find((f) => Math.abs(f.timestamp - us) <= half)
        if (last) return last
        throw new RenderPageError('decode_failed', `frame at ${us} µs never decoded`)
      }
    }
  }

  close(): void {
    this.buffer.forEach((f) => f.close())
    this.buffer = []
    if (this.decoder.state !== 'closed') this.decoder.close()
  }
}
