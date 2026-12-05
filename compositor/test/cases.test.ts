/** The canonical case tables (plans/07-a2 §2.4): sceneAt and audioPlan. */
import audioCases from '../cases/audio_plan.json'
import sceneCases from '../cases/scene_at.json'
import { audioPlan } from '../src/audio'
import { sceneAt } from '../src/scene'
import type { AssetFacts, Facts, ProjectDocument } from '../src/types'

interface CaseTrack {
  kind: 'video' | 'audio' | 'overlay'
  hidden?: boolean
  muted?: boolean
  clips?: { id: string; asset_id: string; timeline_start_ms: number; source_in_ms: number; source_out_ms: number }[]
  items?: { id: string; text: string; timeline_start_ms: number; duration_ms: number }[]
}

const STYLE = { font_size: 64, color: '#FFFFFF', position: 'bottom' as const, background: false }
const FACT_DEFAULTS: AssetFacts = { rate_num: 30, rate_den: 1, frame_count: 300, width: 1920, height: 1080, has_video: true, has_audio: true }

export function documentOf(fps: number, tracks: CaseTrack[]): ProjectDocument {
  return {
    schema_version: 2,
    settings: { width: 1920, height: 1080, fps },
    tracks: tracks.map((t, i) => {
      const base = { id: `t${i}`, name: `Track ${i}`, locked: false, sync_lock: true }
      if (t.kind === 'overlay') {
        return { ...base, kind: 'overlay', hidden: t.hidden ?? false, items: (t.items ?? []).map((item) => ({ ...item, kind: 'text', style: STYLE })) }
      }
      const clipTrack = { ...base, muted: t.muted ?? false, clips: t.clips ?? [] }
      return t.kind === 'video'
        ? { ...clipTrack, kind: 'video', hidden: t.hidden ?? false }
        : { ...clipTrack, kind: 'audio' }
    }),
  }
}

// JSON rows infer as a union where keys absent from a row are `?: undefined`, so entries may be undefined.
export function factsOf(raw: Readonly<Record<string, Partial<AssetFacts> | undefined>>): Facts {
  return Object.fromEntries(Object.entries(raw).map(([id, f]) => [id, { ...FACT_DEFAULTS, ...f }]))
}

describe.each(sceneCases)('sceneAt: $id', (row) => {
  const doc = documentOf(row.fps, row.tracks as CaseTrack[])
  it.each(Object.entries(row.frames))('frame %s', (frame, expected) => {
    const layers = sceneAt(doc, Number(frame), factsOf(row.facts)).map((l) =>
      l.kind === 'video' ? { kind: l.kind, clipId: l.clipId, sourceFrame: l.sourceFrame } : { kind: l.kind, itemId: l.itemId },
    )
    expect(layers).toEqual(expected)
  })
})

it.each(audioCases)('audioPlan: $id', (row) => {
  const plan = audioPlan(documentOf(row.fps, row.tracks as CaseTrack[]), factsOf(row.facts))
  expect(plan.entries.map(({ gain: _gain, assetId: _asset, ...rest }) => rest)).toEqual(row.entries)
  expect(plan.totalSamples).toBe(row.totalSamples)
})
