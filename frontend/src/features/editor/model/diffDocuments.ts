/**
 * The agent review's changes list (plan 09 §4.3, P9-i): what differs between a proposal's
 * `document_before` and `document_after`, compared by stable id. Never compared with the current
 * saved document, so the list is the same whether or not the review is out of date.
 */
import { type ProjectDocument, type Track } from '@/shared/api/types'

export type ChangeKind = 'created' | 'removed' | 'changed' | 'moved'

export interface DocumentChange {
  id: string
  item: 'clip' | 'text' | 'track'
  /** The one primary label, by precedence: created, removed, changed, moved. */
  change: ChangeKind
  /** A changed item whose timeline start or track also changed ("changed, moved"). */
  alsoMoved: boolean
  /** Track kind plus 1-based index among tracks of that kind: "Video 2", "Overlay 1". Counted in
   * the after document, except for removed items (before document). */
  track: string
  /** Text of a text item, for the row label. */
  text?: string
  /** Asset of a clip, for the row label. */
  assetId?: string
  timelineStartMs: number
}

type Item = Record<string, unknown> & { id: string; timeline_start_ms: number }

interface Located {
  item: Item
  kind: 'clip' | 'text'
  trackId: string
  track: string
}

const trackLabel = (track: Track) => `${track.name} (${track.kind})`

function itemsById(doc: ProjectDocument): Map<string, Located> {
  const found = new Map<string, Located>()
  for (const track of doc.tracks) {
    const label = trackLabel(track)
    const items: Item[] = 'clips' in track ? (track.clips as Item[]) : ((track.items ?? []) as Item[])
    const kind = 'clips' in track ? 'clip' : 'text'
    for (const item of items) found.set(item.id, { item, kind, trackId: track.id, track: label })
  }
  return found
}

/** JSON with object keys sorted at every level, so key order never counts as a change. */
function stable(value: unknown): string {
  if (Array.isArray(value)) return `[${value.map(stable).join(',')}]`
  if (value && typeof value === 'object') {
    const entries = Object.entries(value).toSorted(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0))
    return `{${entries.map(([key, v]) => `${JSON.stringify(key)}:${stable(v)}`).join(',')}}`
  }
  return JSON.stringify(value) ?? 'null'
}

/** The item without its position field, for "changed" comparisons. */
function content(item: Item): string {
  const { timeline_start_ms: _start, ...rest } = item
  return stable(rest)
}

function change(where: Located, kind: ChangeKind, alsoMoved = false): DocumentChange {
  return {
    id: where.item.id,
    item: where.kind,
    change: kind,
    alsoMoved,
    track: where.track,
    text: typeof where.item.text === 'string' ? where.item.text : undefined,
    assetId: typeof where.item.asset_id === 'string' ? where.item.asset_id : undefined,
    timelineStartMs: where.item.timeline_start_ms,
  }
}

const trackEntry = (track: Track, kind: ChangeKind, alsoMoved = false): DocumentChange => ({
  id: track.id,
  item: 'track',
  track: trackLabel(track),
  change: kind,
  alsoMoved,
  timelineStartMs: 0,
})
const trackFlags = (track: Track) => ({
  name: track.name,
  locked: track.locked,
  sync_lock: track.sync_lock,
  hidden: 'hidden' in track && track.hidden,
  muted: 'muted' in track && track.muted,
})

/** Report track ordering relative to the tracks that survive the edit. */
function trackChanges(before: ProjectDocument, after: ProjectDocument): DocumentChange[] {
  const old = new Map(before.tracks.map((track) => [track.id, track]))
  const next = new Map(after.tracks.map((track) => [track.id, track]))
  const oldOrder = before.tracks.filter((track) => next.has(track.id)).map((track) => track.id)
  const nextOrder = after.tracks.filter((track) => old.has(track.id)).map((track) => track.id)
  const changes: DocumentChange[] = []
  for (const track of after.tracks) {
    const previous = old.get(track.id)
    if (!previous) {
      changes.push(trackEntry(track, 'created'))
      continue
    }
    const moved = oldOrder.indexOf(track.id) !== nextOrder.indexOf(track.id)
    if (stable(trackFlags(previous)) !== stable(trackFlags(track)))
      changes.push(trackEntry(track, 'changed', moved))
    else if (moved) changes.push(trackEntry(track, 'moved'))
  }
  for (const track of before.tracks) if (!next.has(track.id)) changes.push(trackEntry(track, 'removed'))
  return changes
}

/** Clips and text items that differ, in after-document order, then removed items. */
export function diffDocuments(before: ProjectDocument, after: ProjectDocument): DocumentChange[] {
  const old = itemsById(before)
  const now = itemsById(after)
  const changes: DocumentChange[] = []
  for (const [id, where] of now) {
    const was = old.get(id)
    if (!was) {
      changes.push(change(where, 'created'))
      continue
    }
    const moved = was.item.timeline_start_ms !== where.item.timeline_start_ms || was.trackId !== where.trackId
    if (content(was.item) !== content(where.item)) changes.push(change(where, 'changed', moved))
    else if (moved) changes.push(change(where, 'moved'))
  }
  for (const [id, where] of old) {
    if (!now.has(id)) changes.push(change(where, 'removed'))
  }
  return [...changes, ...trackChanges(before, after)]
}
