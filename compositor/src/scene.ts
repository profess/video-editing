import { containRect, type Rect } from './fit'
import { frameAt, roundHalfUp } from './round'
import { CompositorError, type Facts, type ProjectDocument, type TextStyle, type VideoClip } from './types'

export interface VideoLayer {
  kind: 'video'
  clipId: string
  assetId: string
  sourceFrame: number
  rect: Rect
}

export interface TextLayer {
  kind: 'text'
  itemId: string
  text: string
  style: TextStyle
}

export type Layer = VideoLayer | TextLayer

/** Intermediate frame shown at output frame `n` (segment-relative: the clip's first output
 * frame shows exactly its in point; DECISIONS 018). All-integer maths. */
export function sourceFrame(clip: VideoClip, n: number, fps: number, rateNum: number, rateDen: number, frameCount: number): number {
  const f0 = frameAt(clip.timeline_start_ms, fps)
  const index = roundHalfUp((clip.source_in_ms * fps + (n - f0) * 1000) * rateNum, 1000 * fps * rateDen)
  return Math.min(Math.max(index, 0), frameCount - 1)
}

/** The visible layers at output frame `n`, bottom to top, walking the tracks once in list
 * order: video → its active clip; overlay → its active items in list order; audio → none. */
export function sceneAt(doc: ProjectDocument, n: number, facts: Facts): Layer[] {
  const { fps, width: W, height: H } = doc.settings
  const layers: Layer[] = []
  for (const track of doc.tracks) {
    if (track.kind === 'video' && !track.hidden) {
      for (const clip of track.clips) {
        const end = clip.timeline_start_ms + clip.source_out_ms - clip.source_in_ms
        if (!(frameAt(clip.timeline_start_ms, fps) <= n && n < frameAt(end, fps))) continue
        const asset = facts[clip.asset_id]
        if (asset === undefined || !asset.has_video) throw new CompositorError(`no video facts for asset ${clip.asset_id}`)
        layers.push({
          kind: 'video',
          clipId: clip.id,
          assetId: clip.asset_id,
          sourceFrame: sourceFrame(clip, n, fps, asset.rate_num, asset.rate_den, asset.frame_count),
          rect: containRect(asset.width, asset.height, W, H),
        })
        break // clips never overlap within a track
      }
    } else if (track.kind === 'overlay' && !track.hidden) {
      for (const item of track.items) {
        const start = frameAt(item.timeline_start_ms, fps)
        if (start <= n && n < frameAt(item.timeline_start_ms + item.duration_ms, fps)) {
          layers.push({ kind: 'text', itemId: item.id, text: item.text, style: item.style })
        }
      }
    }
  }
  return layers
}
