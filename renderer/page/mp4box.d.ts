// The few members of mp4box 0.5.3 the render page uses (the package ships no types).
declare module 'mp4box' {
  export interface MP4Sample {
    is_sync: boolean
    cts: number
    duration: number
    timescale: number
    data: Uint8Array
  }
  export interface MP4VideoTrack {
    id: number
    codec: string
    video: { width: number; height: number }
  }
  export interface MP4File {
    onError: (e: string) => void
    onReady: (info: { videoTracks: MP4VideoTrack[] }) => void
    onSamples: (id: number, user: unknown, samples: MP4Sample[]) => void
    setExtractionOptions(id: number, user: unknown, options: { nbSamples: number }): void
    start(): void
    flush(): void
    appendBuffer(buffer: ArrayBuffer & { fileStart?: number }): number
    getTrackById(id: number): { mdia: { minf: { stbl: { stsd: { entries: { avcC?: { write(s: DataStream): void } }[] } } } } }
  }
  export function createFile(): MP4File
  export class DataStream {
    static BIG_ENDIAN: boolean
    constructor(buffer: ArrayBuffer | undefined, byteOffset: number, endianness: boolean)
    buffer: ArrayBuffer
  }
}
