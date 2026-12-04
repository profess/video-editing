/** Validate a POST /renders body (plans/07-a2 §2.5). Pure. */
import { durationFrames, endMs, type AssetFacts, type ProjectDocument } from '@editor/compositor'

export interface AssetEntry extends AssetFacts {
  video_url?: string
  audio_url?: string
}

export interface RenderRequest {
  document: ProjectDocument
  assets: Record<string, AssetEntry>
  output: { upload_url: string }
}

export type Validation = { ok: true; request: RenderRequest } | { ok: false; code: string; message: string }

const invalid = (message: string): Validation => ({ ok: false, code: 'invalid_request', message })
const positive = (n: unknown) => typeof n === 'number' && Number.isInteger(n) && n > 0

export function validateRequest(body: unknown, maxDurationMs: number): Validation {
  if (typeof body !== 'object' || body === null) return invalid('body must be a JSON object')
  const { document, assets, output } = body as Partial<RenderRequest>
  if (!document || !Array.isArray(document.tracks) || !document.settings) return invalid('document is missing')
  if (!assets || typeof assets !== 'object') return invalid('assets is missing')
  if (!output || typeof output.upload_url !== 'string') return invalid('output.upload_url is missing')
  for (const track of document.tracks) {
    if (track.kind === 'overlay') continue
    for (const clip of track.clips) {
      const asset = assets[clip.asset_id]
      if (!asset) return invalid(`no facts for asset ${clip.asset_id}`)
      if (track.kind === 'video') {
        if (!asset.video_url) return invalid(`asset ${clip.asset_id} has no video_url`)
        for (const key of ['rate_num', 'rate_den', 'frame_count', 'width', 'height'] as const) {
          if (!positive(asset[key])) return invalid(`asset ${clip.asset_id}: ${key} must be a positive integer`)
        }
      } else if (!asset.audio_url) {
        return invalid(`asset ${clip.asset_id} on an audio track has no audio_url`)
      }
    }
  }
  if (durationFrames(document) <= 0) return invalid('the project is empty')
  if (endMs(document) > maxDurationMs) {
    return { ok: false, code: 'too_long', message: `the project is longer than ${maxDurationMs} ms` }
  }
  return { ok: true, request: body as RenderRequest }
}
