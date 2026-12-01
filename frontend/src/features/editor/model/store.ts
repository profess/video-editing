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
      id: string
      timeline_start_ms: Ms
      source_in_ms: Ms
      source_out_ms: Ms
      /** Other clips pushed aside to make room (clip id → preview start), plan 04. */
      others?: Record<string, Ms>
    }
  | { kind: 'text'; id: string; timeline_start_ms: Ms; duration_ms: Ms }
  /** A library asset being dragged over the timeline: its ghost and the clips it pushes. */
  | { kind: 'asset'; assetId: string; timeline_start_ms: Ms; duration_ms: Ms; others: Record<string, Ms> }

/** The library asset being dragged. Browsers hide drag data until drop, so the timeline reads
 * the duration for its preview from here. */
export type AssetDrag = { assetId: string; durationMs: Ms } | null

export const MIN_PX_PER_SECOND = 5
export const MAX_PX_PER_SECOND = 400

interface EditorState {
  selection: Selection
  playheadMs: Ms
  playing: boolean
  pxPerSecond: number
  snapping: boolean
  dragPreview: DragPreview | null
  assetDrag: AssetDrag
  agentRunning: boolean

  select: (selection: Selection) => void
  setPlayhead: (ms: Ms) => void
  setPlaying: (playing: boolean) => void
  zoomBy: (factor: number) => void
  setSnapping: (snapping: boolean) => void
  setDragPreview: (preview: DragPreview | null) => void
  setAssetDrag: (drag: AssetDrag) => void
  setAgentRunning: (running: boolean) => void
  reset: () => void
}

const initial = {
  selection: null,
  playheadMs: 0,
  playing: false,
  pxPerSecond: 40,
  snapping: true,
  dragPreview: null,
  assetDrag: null,
  agentRunning: false,
} satisfies Partial<EditorState>

export const useEditorStore = create<EditorState>()((set) => ({
  ...initial,
  select: (selection) => set({ selection }),
  setPlayhead: (ms) => set({ playheadMs: Math.max(0, Math.round(ms)) }),
  setPlaying: (playing) => set({ playing }),
  zoomBy: (factor) =>
    set((state) => ({
      pxPerSecond: Math.min(MAX_PX_PER_SECOND, Math.max(MIN_PX_PER_SECOND, state.pxPerSecond * factor)),
    })),
  setSnapping: (snapping) => set({ snapping }),
  setDragPreview: (dragPreview) => set({ dragPreview }),
  setAssetDrag: (assetDrag) => set({ assetDrag }),
  setAgentRunning: (agentRunning) => set({ agentRunning }),
  reset: () => set(initial),
}))
