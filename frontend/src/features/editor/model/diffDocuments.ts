/**
 * The agent review's changes list (plan 09 §4.3, P9-i): what differs between a proposal's
 * `document_before` and `document_after`, compared by stable id. Never compared with the current
 * saved document, so the list is the same whether or not the review is out of date.
 */
import { isTrackShownOnTimeline, type ProjectDocument, type Track } from '@/shared/api/types'

export type ChangeKind = 'created' | 'removed' | 'changed' | 'moved'

export interface DocumentChange {
  id: string
  item: 'clip' | 'text'
  /** The one primary label, by precedence: created, removed, changed, moved. */
  change: ChangeKind
  /** A changed item whose timeline start or track also changed ("changed, moved"). */
  alsoMoved: boolean
  /** Track kind plus 1-based index among tracks of that kind: "Video 2", "Overlay 1". Counted in
   * the after document, except for removed items (before document). */
  track: string
  /** The item's track is one the timeline does not draw (`isTrackShownOnTimeline`). */
  hidden: boolean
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

const KIND_LABEL: Record<Track['kind'], string> = { video: 'Video', audio: 'Audio', overlay: 'Overlay' }

function itemsById(doc: ProjectDocument): Map<string, Located> {
  const found = new Map<string, Located>()
  const counts: Partial<Record<Track['kind'], number>> = {}
  for (const track of doc.tracks) {
    const index = (counts[track.kind] = (counts[track.kind] ?? 0) + 1)
    const label = `${KIND_LABEL[track.kind]} ${index}`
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

function change(doc: ProjectDocument, where: Located, kind: ChangeKind, alsoMoved = false): DocumentChange {
  return {
    id: where.item.id,
    item: where.kind,
    change: kind,
    alsoMoved,
    track: where.track,
    hidden: !isTrackShownOnTimeline(doc, where.trackId),
    text: typeof where.item.text === 'string' ? where.item.text : undefined,
    assetId: typeof where.item.asset_id === 'string' ? where.item.asset_id : undefined,
    timelineStartMs: where.item.timeline_start_ms,
  }
}

/** Clips and text items that differ, in after-document order, then removed items. */
export function diffDocuments(before: ProjectDocument, after: ProjectDocument): DocumentChange[] {
  const old = itemsById(before)
  const now = itemsById(after)
  const changes: DocumentChange[] = []
  for (const [id, where] of now) {
    const was = old.get(id)
    if (!was) {
      changes.push(change(after, where, 'created'))
      continue
    }
    const moved = was.item.timeline_start_ms !== where.item.timeline_start_ms || was.trackId !== where.trackId
    if (content(was.item) !== content(where.item)) changes.push(change(after, where, 'changed', moved))
    else if (moved) changes.push(change(after, where, 'moved'))
  }
  for (const [id, where] of old) {
    if (!now.has(id)) changes.push(change(before, where, 'removed'))
  }
  return changes
}
