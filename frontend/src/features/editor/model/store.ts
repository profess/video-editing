/**
 * Editor UI state (never server data): selection, playhead, zoom, drag preview, agent lock.
 * Components subscribe with selectors so per-frame playhead updates re-render only what reads it.
 */
import { create } from 'zustand'

import type { Ms } from '@/shared/lib/time'

export type Selection = { kind: 'clip' | 'text'; id: string } | null

/** An item as it would be after the drag in progress (not yet committed). */
export type DragPreview =
  | {
      kind: 'clip'
      targetRow?: string
      id: string
      timeline_start_ms: Ms
      source_in_ms: Ms
      source_out_ms: Ms
      /** Other clips pushed aside to make room (clip id → preview start), plan 04. */
      others?: Record<string, Ms>
    }
  | { kind: 'text'; targetRow?: string; id: string; timeline_start_ms: Ms; duration_ms: Ms }
  /** A library asset being dragged over the timeline: its ghost and the clips it pushes. */
  | {
      kind: 'asset'
      targetRow?: string
      assetId: string
      timeline_start_ms: Ms
      duration_ms: Ms
      others: Record<string, Ms>
    }

/** Which document the editor shows while an agent proposal is open (plan 09 §4.3). */
export type ReviewView = 'current' | 'proposed'

/** The library asset being dragged. Browsers hide drag data until drop, so the timeline reads
 * the duration for its preview from here. */
export type AssetDrag = { assetId: string; durationMs: Ms } | null

export const MIN_PX_PER_SECOND = 5
export const MAX_PX_PER_SECOND = 400

interface EditorState {
  selection: Selection
  playheadMs: Ms
  seekRevision: number
  playing: boolean
  soloTrackIds: string[]
  toggleSolo: (id: string) => void
  pxPerSecond: number
  snapping: boolean
  dragPreview: DragPreview | null
  assetDrag: AssetDrag
  /** A Normal agent job is running: the timeline shows its soft-lock banner. */
  agentRunning: boolean
  /** Any agent job (Normal or Plan) is queued or running: one at a time (plan 09 §4.3). */
  agentJobActive: boolean
  /** Agent review (plan 09 §4.3, P9-i/P9-k). The proposal itself is server data (the job). */
  reviewView: ReviewView
  openReviewJobId: string | null
  reviewOwnerJobId: string | null
  /** The job whose Apply is in flight (until the post-Apply project refetch settles). */
  applyingJobId: string | null

  select: (selection: Selection) => void
  setPlayhead: (ms: Ms) => void
  advancePlayback: (ms: Ms) => void
  setPlaying: (playing: boolean) => void
  zoomBy: (factor: number) => void
  setSnapping: (snapping: boolean) => void
  setDragPreview: (preview: DragPreview | null) => void
  setAssetDrag: (drag: AssetDrag) => void
  setAgentRunning: (running: boolean) => void
  setAgentJobActive: (active: boolean) => void
  setReviewView: (view: ReviewView) => void
  /** Open a review (or close it with null). Never switches to Proposed by itself; closing returns
   * to Current. */
  openReview: (jobId: string | null) => void
  setReviewOwner: (jobId: string | null) => void
  setApplyingJobId: (jobId: string | null) => void
  reset: () => void
}

const initial = {
  selection: null,
  playheadMs: 0,
  seekRevision: 0,
  playing: false,
  soloTrackIds: [] as string[],
  pxPerSecond: 40,
  snapping: true,
  dragPreview: null,
  assetDrag: null,
  agentRunning: false,
  agentJobActive: false,
  reviewView: 'current' as ReviewView,
  openReviewJobId: null,
  reviewOwnerJobId: null,
  applyingJobId: null,
} satisfies Partial<EditorState>

export const useEditorStore = create<EditorState>()((set) => ({
  ...initial,
  toggleSolo: (id) =>
    set(({ soloTrackIds }) => ({
      soloTrackIds: soloTrackIds.includes(id)
        ? soloTrackIds.filter((trackId) => trackId !== id)
        : [...soloTrackIds, id],
    })),
  select: (selection) => set({ selection }),
  setPlayhead: (ms) =>
    set((state) => ({ playheadMs: Math.max(0, Math.round(ms)), seekRevision: state.seekRevision + 1 })),
  advancePlayback: (ms) => set({ playheadMs: Math.max(0, Math.round(ms)) }),
  setPlaying: (playing) => set({ playing }),
  zoomBy: (factor) =>
    set((state) => ({
      pxPerSecond: Math.min(MAX_PX_PER_SECOND, Math.max(MIN_PX_PER_SECOND, state.pxPerSecond * factor)),
    })),
  setSnapping: (snapping) => set({ snapping }),
  setDragPreview: (dragPreview) => set({ dragPreview }),
  setAssetDrag: (assetDrag) => set({ assetDrag }),
  setAgentRunning: (agentRunning) => set({ agentRunning }),
  setAgentJobActive: (agentJobActive) => set({ agentJobActive }),
  setReviewView: (reviewView) => set({ reviewView }),
  openReview: (openReviewJobId) =>
    set((state) => ({
      openReviewJobId,
      reviewView: openReviewJobId === null ? 'current' : state.reviewView,
    })),
  setReviewOwner: (reviewOwnerJobId) => set({ reviewOwnerJobId }),
  setApplyingJobId: (applyingJobId) => set({ applyingJobId }),
  reset: () => set(initial),
}))
