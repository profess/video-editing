export interface SampleInfo {
  timestampUs: number
  durationUs: number
  isKey: boolean
  offset: number
  size: number
}

export interface Track {
  config: VideoDecoderConfig
  samples: readonly SampleInfo[]
  chunks(from: number, to: number): Promise<EncodedVideoChunk[]>
}

/** Find the closest preceding random-access point in decode order. */
export function keyframeAtOrBefore(samples: readonly SampleInfo[], us: number): number {
  let key = 0
  for (const [index, sample] of samples.entries()) {
    if (sample.isKey && sample.timestampUs <= us) key = index
  }
  return key
}

export class MediaReadError extends Error {
  readonly code: 'media_unavailable' | 'decode_failed'

  constructor(code: 'media_unavailable' | 'decode_failed', message: string) {
    super(message)
    this.code = code
  }
}
