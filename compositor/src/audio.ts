import { durationFrames, frameAt, roundHalfUp } from './round'
import { CompositorError, type Clip, type Facts, type ProjectDocument } from './types'

export const SAMPLE_RATE = 48000

export interface AudioPlanEntry {
  clipId: string
  assetId: string
  /** Where the clip starts in the output (samples, frame-snapped like the video). */
  startSample: number
  /** Where it starts in the asset's WAV (samples; WAV sample 0 = source time 0). */
  sourceStartSample: number
  lengthSamples: number
  gain: number
}

export interface AudioPlan {
  entries: AudioPlanEntry[]
  totalSamples: number
}

/** Every clip that makes sound: clips on video tracks whose asset has audio, and every clip
 * on an audio track. Boundaries snap to output frames, as the FFmpeg export's segments do. */
export function audioPlan(doc: ProjectDocument, facts: Facts): AudioPlan {
  const fps = doc.settings.fps
  const entries: AudioPlanEntry[] = []
  const add = (clip: Clip) => {
    const f0 = frameAt(clip.timeline_start_ms, fps)
    const f1 = frameAt(clip.timeline_start_ms + clip.source_out_ms - clip.source_in_ms, fps)
    const startSample = roundHalfUp(f0 * SAMPLE_RATE, fps)
    entries.push({
      clipId: clip.id,
      assetId: clip.asset_id,
      startSample,
      sourceStartSample: clip.source_in_ms * (SAMPLE_RATE / 1000),
      lengthSamples: roundHalfUp(f1 * SAMPLE_RATE, fps) - startSample,
      gain: 1,
    })
  }
  for (const track of doc.tracks) {
    if (track.kind === 'overlay' || track.muted) continue
    for (const clip of track.clips) {
      const asset = facts[clip.asset_id]
      if (asset === undefined) throw new CompositorError(`no facts for asset ${clip.asset_id}`)
      if (track.kind === 'audio' && !asset.has_audio) throw new CompositorError(`asset ${clip.asset_id} has no audio`)
      if (asset.has_audio) add(clip)
    }
  }
  return { entries, totalSamples: roundHalfUp(durationFrames(doc) * SAMPLE_RATE, fps) }
}
