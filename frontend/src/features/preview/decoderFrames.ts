import type { Facts, VideoLayer } from '@editor/compositor'
import { demuxRanged, Reader, type Track } from '@editor/compositor/media'

export class FrameFailure extends Error {
  readonly assetId: string

  constructor(assetId: string, cause: unknown) {
    super('Preview frame unavailable', { cause })
    this.assetId = assetId
  }
}

export class DecoderFrames {
  private readonly tracks = new Map<string, Promise<Track>>()
  private readonly readers = new Map<string, Reader>()
  private readonly videos = new Map<string, HTMLVideoElement>()
  private readonly approximate: () => void

  constructor(approximate: () => void) {
    this.approximate = approximate
  }

  async frame(layer: VideoLayer, facts: Facts, url: string): Promise<CanvasImageSource> {
    const fact = facts[layer.assetId]
    if (!fact) throw new FrameFailure(layer.assetId, 'Missing proxy facts')
    try {
      if (typeof VideoDecoder !== 'undefined') {
        let reader = this.readers.get(layer.clipId)
        if (!reader) {
          const pending = this.tracks.get(url) ?? demuxRanged(url)
          this.tracks.set(url, pending)
          const track = await pending
          const support = await VideoDecoder.isConfigSupported(track.config)
          if (!support.supported) return await this.seek(layer, url, fact.rate_num / fact.rate_den)
          reader = new Reader(
            track,
            (1e6 * fact.rate_den) / fact.rate_num,
            Math.round(fact.rate_num / fact.rate_den),
          )
          this.readers.set(layer.clipId, reader)
        }
        return await reader.frameAt(Math.round((layer.sourceFrame * 1e6 * fact.rate_den) / fact.rate_num))
      }
      return await this.seek(layer, url, fact.rate_num / fact.rate_den)
    } catch (error) {
      throw new FrameFailure(layer.assetId, error)
    }
  }

  private async seek(layer: VideoLayer, url: string, rate: number): Promise<HTMLVideoElement> {
    this.approximate()
    let video = this.videos.get(layer.clipId)
    if (!video) {
      video = document.createElement('video')
      video.muted = true
      video.preload = 'auto'
      video.src = url
      this.videos.set(layer.clipId, video)
    }
    const element = video
    const position = (layer.sourceFrame + 0.5) / rate
    await new Promise<void>((resolve, reject) => {
      const finish = (error?: Error) => {
        clearTimeout(timer)
        element.removeEventListener('seeked', ready)
        element.removeEventListener('error', failed)
        if (error) reject(error)
        else resolve()
      }
      const ready = () => finish()
      const failed = () => finish(new Error('Proxy seek failed'))
      const timer = setTimeout(failed, 5000)
      element.addEventListener('seeked', ready)
      element.addEventListener('error', failed)
      if (Math.abs(element.currentTime - position) < 0.0001 && element.readyState >= 2 && !element.seeking)
        ready()
      else element.currentTime = position
    })
    return element
  }

  retain(clips: ReadonlySet<string>): void {
    for (const [id, reader] of this.readers) {
      if (!clips.has(id)) {
        reader.close()
        this.readers.delete(id)
      }
    }
    for (const [id, video] of this.videos) {
      if (!clips.has(id)) {
        video.removeAttribute('src')
        video.load()
        this.videos.delete(id)
      }
    }
  }

  close(): void {
    this.retain(new Set())
    this.tracks.clear()
  }
}
