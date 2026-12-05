import type { AssetFacts, ProjectDocument } from '@editor/compositor'

import type { Asset } from '@/shared/api/types'

export type Availability = { name: string; status: 'preparing' | 'failed' | 'missing' }

/** Keep unavailable media out of the compositor while leaving the source document intact. */
export function previewInput(doc: ProjectDocument, assets: Asset[] | undefined, failed: ReadonlySet<string>) {
  const byId = new Map(assets?.map((asset) => [asset.id, asset]))
  const facts: Record<string, AssetFacts> = {}
  const unavailable = new Map<string, Availability>()
  const playableDoc: ProjectDocument = {
    ...doc,
    tracks: doc.tracks.map((track) => {
      if (track.kind === 'overlay') return track
      const clips = track.clips.filter(({ asset_id: id }) => {
        const asset = byId.get(id)
        if (asset?.media.proxy === 'ready' && asset.preview_facts && !failed.has(id)) {
          facts[id] = asset.preview_facts
          return true
        }
        const status =
          !asset && assets
            ? 'missing'
            : failed.has(id) || asset?.media.proxy === 'failed'
              ? 'failed'
              : 'preparing'
        unavailable.set(id, { name: asset?.original_filename ?? id, status })
        return false
      })
      return { ...track, clips }
    }),
  }
  return { playableDoc, facts, unavailable }
}
