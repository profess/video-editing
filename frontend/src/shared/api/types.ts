/**
 * Domain types re-exported from the generated OpenAPI schema (never hand-written copies).
 * Regenerate with `npm run gen:api` whenever backend schemas change.
 */
import type { components } from './schema'

type Schemas = components['schemas']

export type UploadRules = Schemas['UploadRulesOut']

export type Project = Schemas['ProjectOut']
export type ProjectSummary = Schemas['ProjectSummary']
export type ProjectDocument = Schemas['ProjectDocument']
export type ProjectSettings = Schemas['ProjectSettings']
export type VideoClip = Schemas['VideoClip']
export type TextItem = Schemas['TextItem']
export type TextStyle = Schemas['TextStyle']
export type Asset = Schemas['AssetOut']
export type Job = Schemas['JobOut']
export type HistoryEntry = Schemas['HistoryEntryOut']
export type OperationsResponse = Schemas['OperationsResponse']
export type DocumentResponse = Schemas['DocumentResponse']
export type Track = ProjectDocument['tracks'][number]
export type AgentOperation = Schemas['AgentOperationOut']
/** Agent job results (plan 09): read them through `agentResultOf` (`@/features/editor/model`). */
export type AppliedAgentResult = Schemas['AppliedAgentResult']
export type ProposalAgentResult = Schemas['ProposalAgentResult']
export type Proposal = Schemas['Proposal']
export type AgentMode = NonNullable<Schemas['AgentRequest']['mode']>
export type AgentRequest = Schemas['AgentRequest']

/** One edit operation as sent to `POST /projects/{id}/operations`. */
export type Operation = Schemas['OperationsRequest']['operations'][number]
export type OperationName = Operation['op']
export type OperationParams<K extends OperationName> = Extract<Operation, { op: K }>['params']

/** Build a fully typed operation: `op("split_clip", { clip_id, at_ms })`. */
export function op<K extends OperationName>(name: K, params: OperationParams<K>): Operation {
  return { op: name, params } as Operation
}

/**
 * Document v2 (plans/07-a1): tracks in stacking order, bottom to top. Until the multi-track
 * timeline (step A5) the editor shows the main track (first video track) and the default
 * overlay track (last overlay track), matching where the backend puts clips and text when an
 * operation omits `track_id`. `isTrackShownOnTimeline` is that rule, shared with the agent
 * review's changes list (plan 09 §4.3).
 */
export function isTrackShownOnTimeline(doc: ProjectDocument, trackId: string): boolean {
  return (
    doc.tracks.find((t) => t.kind === 'video')?.id === trackId ||
    doc.tracks.findLast((t) => t.kind === 'overlay')?.id === trackId
  )
}

export function videoClips(doc: ProjectDocument): VideoClip[] {
  const track = doc.tracks.find((t) => t.kind === 'video' && isTrackShownOnTimeline(doc, t.id))
  return track && 'clips' in track ? (track.clips ?? []) : []
}

export function textItems(doc: ProjectDocument): TextItem[] {
  const track = doc.tracks.find((t) => t.kind === 'overlay' && isTrackShownOnTimeline(doc, t.id))
  return track && 'items' in track ? (track.items ?? []) : []
}

export function clipDuration(clip: Pick<VideoClip, 'source_in_ms' | 'source_out_ms'>): number {
  return clip.source_out_ms - clip.source_in_ms
}

export function clipEnd(clip: VideoClip): number {
  return clip.timeline_start_ms + clipDuration(clip)
}

export function textEnd(item: TextItem): number {
  return item.timeline_start_ms + item.duration_ms
}

/** End of the last clip or item on any track (matches the backend's `duration_ms`). */
export function documentDuration(doc: ProjectDocument): number {
  const ends = doc.tracks.flatMap((track) =>
    'clips' in track ? (track.clips ?? []).map(clipEnd) : (track.items ?? []).map(textEnd),
  )
  return Math.max(0, ...ends)
}
