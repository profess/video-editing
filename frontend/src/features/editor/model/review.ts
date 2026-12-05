/**
 * Agent review in the editor (plan 09 §4.2-4.3): the displayed document (saved or proposed),
 * what happens when the displayed source changes, and applying a proposal.
 */
import { useMutation, useQueryClient } from '@tanstack/react-query'
import { useEffect, useRef } from 'react'
import { toast } from 'sonner'

import { ApiError, api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import { documentDuration, type Job, type Project, type ProjectDocument } from '@/shared/api/types'

import { reviewableProposal } from './agentResult'
import { useJob } from './jobs'
import { editScope, useProjectDocument } from './project'
import { useEditorStore } from './store'

/**
 * The document the editor shows: the open review's `document_after` while Proposed is shown,
 * else the saved project. Timeline, preview, inspector, transport and playback shortcuts read
 * duration and frame rate from it; export and history keep using the saved project.
 */
export function useDisplayedDocument(projectId: string): ProjectDocument | undefined {
  return useDisplayed(projectId).doc
}

/** The displayed document and its source: `proposed:<job id>` only once that proposal is
 * loaded (until then the saved document is shown). */
function useDisplayed(projectId: string): { doc: ProjectDocument | undefined; source: string } {
  const saved = useProjectDocument(projectId)
  const proposed = useEditorStore((s) => s.reviewView === 'proposed')
  const openJobId = useEditorStore((s) => s.openReviewJobId)
  const job = useJob(proposed ? openJobId : null).data
  const proposal = proposed ? reviewableProposal(job)?.proposal : null
  return proposal
    ? { doc: proposal.document_after, source: `proposed:${openJobId}` }
    : { doc: saved, source: 'current' }
}

/** Whether the editor is view-only because a proposal is shown. */
export const useIsProposedView = (): boolean => useEditorStore((s) => s.reviewView === 'proposed')

function itemIds(doc: ProjectDocument): Set<string> {
  return new Set(
    doc.tracks.flatMap((track) =>
      'clips' in track ? (track.clips ?? []).map((c) => c.id) : (track.items ?? []).map((t) => t.id),
    ),
  )
}

/** Pause, clamp the playhead to `doc`, and clear a selection `doc` doesn't contain. */
export function settleOnDocument(doc: ProjectDocument | undefined): void {
  const { setPlaying, playheadMs, setPlayhead, selection, select } = useEditorStore.getState()
  setPlaying(false)
  if (!doc) return
  const duration = documentDuration(doc)
  if (playheadMs > duration) setPlayhead(duration)
  if (selection && !itemIds(doc).has(selection.id)) select(null)
}

/**
 * When the displayed source changes (Current ↔ Proposed, or another review opens while Proposed
 * is shown), never on an ordinary project refetch: pause, clamp, and drop a missing selection.
 * Mounted once per editor.
 */
export function useDisplayedSourceSync(projectId: string): void {
  const { doc, source } = useDisplayed(projectId)
  const last = useRef(source)
  useEffect(() => {
    if (last.current === source) return
    last.current = source
    settleOnDocument(doc)
  }, [source, doc])
}

/** Close a review that was applied: back to Current on the new saved document (plan 09 §4.3). */
export function closeAppliedReview(savedDoc: ProjectDocument | undefined, jobId: string): void {
  const state = useEditorStore.getState()
  if (state.openReviewJobId === jobId) {
    state.openReview(null)
    settleOnDocument(savedDoc)
  }
  if (useEditorStore.getState().reviewOwnerJobId === jobId) state.setReviewOwner(null)
}

/** What happened to an Apply: the review card reacts to it. */
export type ApplyOutcome = 'applied' | 'out_of_date' | 'unapplyable' | 'failed'

/**
 * Apply a proposal (`POST /jobs/{id}/apply`). Its own mutation in the same per-project scope as
 * edits, undo and redo, so it runs after any queued manual edit. A named exception to "all edits
 * go through commit()": it sends no operations, only asks the server to replay a stored
 * proposal, and it is the one write allowed while Proposed is shown.
 */
export function useApplyProposal(projectId: string) {
  const queryClient = useQueryClient()
  const mutation = useMutation({
    scope: editScope(projectId),
    mutationFn: (jobId: string) =>
      unwrap(api.POST('/jobs/{job_id}/apply', { params: { path: { job_id: jobId } } })),
  })

  const refetchProject = () => queryClient.refetchQueries({ queryKey: queryKeys.project(projectId) })
  const savedDoc = () => queryClient.getQueryData<Project>(queryKeys.project(projectId))?.document

  const apply = async (jobId: string): Promise<ApplyOutcome> => {
    const { setApplyingJobId } = useEditorStore.getState()
    setApplyingJobId(jobId)
    try {
      const { applied_version } = await mutation.mutateAsync(jobId)
      // The job stopped polling when it succeeded: record the applied version in the cache, so the
      // turn offers Undo and isn't shown as Out of date, then confirm with the server.
      queryClient.setQueryData<Job>(queryKeys.job(jobId), (old) =>
        old?.result ? ({ ...old, result: { ...old.result, applied_version } } as Job) : old,
      )
      void queryClient.invalidateQueries({ queryKey: queryKeys.job(jobId) })
      void queryClient.invalidateQueries({ queryKey: queryKeys.history(projectId) })
      await refetchProject()
      closeAppliedReview(savedDoc(), jobId)
      return 'applied'
    } catch (error) {
      if (error instanceof ApiError && error.code === 'version_conflict') {
        await refetchProject()
        return 'out_of_date'
      }
      if (
        error instanceof ApiError &&
        (error.code === 'proposal_unsupported' || error.code === 'proposal_replay_failed')
      ) {
        return 'unapplyable'
      }
      if (error instanceof ApiError && error.status === 0) {
        // No response: the Apply may have landed. Refetch so the Out of date / lost-response
        // checks decide.
        void queryClient.invalidateQueries({ queryKey: queryKeys.job(jobId) })
        await refetchProject()
      }
      toast.error(error instanceof Error ? error.message : 'Applying the proposal failed')
      return 'failed'
    } finally {
      setApplyingJobId(null)
    }
  }

  return { apply }
}
