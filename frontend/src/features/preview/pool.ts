import { frameAt, type ProjectDocument } from '@editor/compositor'

export interface Slot {
  key: string
  assetId: string
  clipId: string
  element: 'video' | 'audio'
  active: boolean
  seekMs: number
  startFrame: number
}

/** Choose active slots on snapped boundaries, then the first eligible preload from each track. */
export function poolPlan(doc: ProjectDocument, n: number, ms: number, cap = 6, preloadMs = 2000) {
  const tracks = [
    ...doc.tracks.filter((t) => t.kind === 'video'),
    ...doc.tracks.filter((t) => t.kind === 'audio'),
  ]
  const { fps } = doc.settings
  const active: Slot[] = []
  const preload: Slot[] = []
  for (const track of tracks) {
    let previous: (typeof track.clips)[number] | undefined
    let key = ''
    for (const clip of track.clips) {
      const duration = clip.source_out_ms - clip.source_in_ms
      const startFrame = frameAt(clip.timeline_start_ms, fps)
      const endFrame = frameAt(clip.timeline_start_ms + duration, fps)
      const continuous =
        previous?.asset_id === clip.asset_id &&
        previous.source_out_ms === clip.source_in_ms &&
        previous.timeline_start_ms + previous.source_out_ms - previous.source_in_ms === clip.timeline_start_ms
      if (!continuous) key = clip.id
      previous = clip
      if (startFrame === endFrame || n >= endFrame) continue
      if (((startFrame - n) * 1000) / fps > preloadMs) break
      const isActive = n >= startFrame
      const slot: Slot = {
        key,
        clipId: clip.id,
        assetId: clip.asset_id,
        element: track.kind,
        active: isActive,
        startFrame,
        seekMs:
          clip.source_in_ms +
          (isActive ? Math.max(0, Math.min(duration, ms - (startFrame * 1000) / fps)) : 0),
      }
      if (isActive) active.push(slot)
      else {
        if (active.at(-1)?.key !== key) preload.push(slot)
        break
      }
    }
  }
  preload.sort((a, b) => a.startFrame - b.startFrame)
  return {
    slots: [...active, ...preload].slice(0, cap),
    overflow: new Set(active.slice(cap).map((slot) => slot.clipId)),
  }
}
