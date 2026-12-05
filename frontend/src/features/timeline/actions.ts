/**
 * Timeline commands shared by the toolbar, keyboard shortcuts, and other features.
 * Each command builds an operation group and commits it through useEditProject.
 */
import { toast } from 'sonner'

import { useDisplayedDocument, useEditProject, useEditorStore } from '@/features/editor/model'
import { clipEnd, op, textItems, videoClips } from '@/shared/api/types'
import { minDuration, snapToFrame, type Ms } from '@/shared/lib/time'

import { clipAt } from './geometry'

export const DEFAULT_TEXT_DURATION_MS = 3000

export function useTimelineActions(projectId: string) {
  const doc = useDisplayedDocument(projectId)
  const { commit } = useEditProject(projectId)

  const split = async () => {
    if (!doc) return
    const { playheadMs, selection } = useEditorStore.getState()
    const fps = doc.settings.fps
    const at = snapToFrame(playheadMs, fps)
    const selected =
      selection?.kind === 'clip' ? videoClips(doc).find((c) => c.id === selection.id) : undefined
    const clip =
      selected && selected.timeline_start_ms < at && at < clipEnd(selected) ? selected : clipAt(doc, at)
    const min = minDuration(fps)
    if (!clip || at - clip.timeline_start_ms < min || clipEnd(clip) - at < min) {
      toast.info('Move the playhead inside a clip to split it.')
      return
    }
    const result = await commit([op('split_clip', { clip_id: clip.id, at_ms: at })])
    const rightHalf = result?.results[0]?.created_ids[0]
    if (rightHalf) useEditorStore.getState().select({ kind: 'clip', id: rightHalf })
  }

  const deleteSelection = async (ripple: boolean) => {
    const { selection, select } = useEditorStore.getState()
    if (!selection) return
    const operations =
      selection.kind === 'clip'
        ? [op('delete_clip', { clip_id: selection.id, ripple })]
        : [op('delete_text', { text_id: selection.id })]
    if (await commit(operations)) select(null)
  }

  const addText = async (text = 'Title') => {
    if (!doc) return
    const start = snapToFrame(useEditorStore.getState().playheadMs, doc.settings.fps)
    const result = await commit([
      op('add_text', { text, timeline_start_ms: start, duration_ms: DEFAULT_TEXT_DURATION_MS }),
    ])
    const id = result?.results[0]?.created_ids[0]
    if (id) useEditorStore.getState().select({ kind: 'text', id })
  }

  /** Place an asset at `startMs`, making room if needed (plan 04), or append after the last clip. */
  const addClip = async (assetId: string, startMs?: Ms) => {
    const result = await commit([
      op(
        'add_clip',
        startMs === undefined
          ? { asset_id: assetId }
          : { asset_id: assetId, timeline_start_ms: startMs, make_room: true },
      ),
    ])
    const id = result?.results[0]?.created_ids[0]
    if (id) useEditorStore.getState().select({ kind: 'clip', id })
  }

  return { split, deleteSelection, addText, addClip, hasText: doc ? textItems(doc).length > 0 : false }
}
