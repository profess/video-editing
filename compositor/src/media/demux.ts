/// <reference path="./mp4box.d.ts" />

import { createFile, DataStream, type MP4VideoTrack } from 'mp4box'

import { MediaReadError, type SampleInfo, type Track } from './track'

const PREFIX = 1024 * 1024

function parse(buffer: ArrayBuffer): { config: VideoDecoderConfig; samples: SampleInfo[] } {
  const file = createFile()
  let video: MP4VideoTrack | undefined
  file.onError = (message) => { throw new MediaReadError('decode_failed', String(message)) }
  file.onReady = (info) => { video = info.videoTracks[0] }
  file.appendBuffer(Object.assign(buffer, { fileStart: 0 }))
  file.flush()
  if (!video) throw new MediaReadError('decode_failed', 'no video track')
  const track = file.getTrackById(video.id)
  const entry = track.mdia.minf.stbl.stsd.entries[0]
  const config: VideoDecoderConfig = { codec: video.codec, codedWidth: video.video.width, codedHeight: video.video.height }
  if (entry?.avcC) {
    const stream = new DataStream(undefined, 0, DataStream.BIG_ENDIAN)
    entry.avcC.write(stream)
    config.description = new Uint8Array(stream.buffer, 8)
  }
  return {
    config,
    samples: track.samples.map((sample) => ({
      timestampUs: Math.round(sample.cts * 1e6 / sample.timescale),
      durationUs: Math.round(sample.duration * 1e6 / sample.timescale),
      isKey: sample.is_sync,
      offset: sample.offset,
      size: sample.size,
    })),
  }
}

type ReadBytes = (start: number, end: number) => Promise<ArrayBuffer>

function withChunks(metadata: ReturnType<typeof parse>, read: ReadBytes): Track {
  return {
    ...metadata,
    async chunks(from, to) {
      if (from === to) return []
      const samples = metadata.samples.slice(from, to)
      const start = Math.min(...samples.map((s) => s.offset))
      const end = Math.max(...samples.map((s) => s.offset + s.size))
      const buffer = await read(start, end)
      return samples.map((sample) => new EncodedVideoChunk({
        type: sample.isKey ? 'key' : 'delta',
        timestamp: sample.timestampUs,
        duration: sample.durationUs,
        data: new Uint8Array(buffer, sample.offset - start, sample.size),
      }))
    },
  }
}

/** Open an export intermediate from a single downloaded copy. */
export async function demuxWhole(url: string): Promise<Track> {
  const response = await fetch(url)
  if (!response.ok) throw new MediaReadError('media_unavailable', `GET answered ${response.status}`)
  const buffer = await response.arrayBuffer()
  return withChunks(parse(buffer.slice(0)), async (start, end) => buffer.slice(start, end))
}

/** Read the faststart header, then fetch one byte window for each requested chunk batch. */
export async function demuxRanged(url: string, fetchFn: typeof fetch = fetch): Promise<Track> {
  let total = Infinity
  const read: ReadBytes = async (start, end) => {
    try {
      const response = await fetchFn(url, {
        headers: { Range: `bytes=${start}-${end - 1}` },
        signal: AbortSignal.timeout(5000),
      })
      const contentRange = /^bytes (\d+)-(\d+)\/(\d+)$/.exec(response.headers.get('Content-Range') ?? '')
      if (response.status !== 206 || !contentRange) {
        throw new MediaReadError('media_unavailable', `invalid range response (${response.status})`)
      }
      const size = Number(contentRange[3])
      const expectedEnd = Math.min(size, end)
      const buffer = await response.arrayBuffer()
      if (Number(contentRange[1]) !== start || Number(contentRange[2]) !== expectedEnd - 1 ||
          buffer.byteLength !== expectedEnd - start || (total !== Infinity && size !== total)) {
        throw new MediaReadError('media_unavailable', 'inconsistent MP4 range')
      }
      total = size
      return buffer
    } catch (error) {
      if (error instanceof MediaReadError) throw error
      throw new MediaReadError('media_unavailable', error instanceof Error ? error.message : String(error))
    }
  }
  const prefix = await read(0, PREFIX)
  const view = new DataView(prefix)
  for (let offset = 0; offset + 8 <= view.byteLength;) {
    const header = offset + 16 <= view.byteLength || view.getUint32(offset) !== 1
      ? new DataView(prefix, offset) : new DataView(await read(offset, offset + 16))
    const size32 = header.getUint32(0)
    if (size32 === 1 && header.byteLength < 16) break
    const size = size32 === 1 ? Number(header.getBigUint64(8)) : size32 || total - offset
    const end = offset + size
    if (size < (size32 === 1 ? 16 : 8) || !Number.isSafeInteger(end) || end > total) break
    if (header.getUint32(4) === 0x6d6f6f76) {
      if (end <= prefix.byteLength) return withChunks(parse(prefix.slice(0, end)), read)
      const tail = await read(prefix.byteLength, end)
      const metadata = new Uint8Array(end)
      metadata.set(new Uint8Array(prefix))
      metadata.set(new Uint8Array(tail), prefix.byteLength)
      return withChunks(parse(metadata.buffer), read)
    }
    offset = end
  }
  throw new MediaReadError('decode_failed', 'faststart MP4 has no complete moov header in the prefix')
}
