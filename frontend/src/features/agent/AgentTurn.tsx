import { useQueryClient } from '@tanstack/react-query'
import { EyeIcon, Loader2Icon, RotateCcwIcon, Undo2Icon } from 'lucide-react'
import { useEffect, useState } from 'react'

import {
  agentResultOf,
  isJobActive,
  reviewableProposal,
  reviewStatus,
  useEditorStore,
  useJob,
  useProject,
  useUndoRedo,
} from '@/features/editor/model'
import { useHistory } from '@/features/history'
import { queryKeys } from '@/shared/api/queryKeys'
import { cn } from '@/shared/lib/utils'
import { Badge } from '@/shared/ui/badge'
import { Button } from '@/shared/ui/button'

import { agentErrorMessage } from './agentErrors'
import type { UiMode } from './agentMode'
import { OperationList } from './OperationList'
import { ReviewCard } from './ReviewCard'

/** One agent request as submitted (kept client-side; `JobOut` doesn't expose job input). */
export interface AgentRequestInput {
  /** The request, or for a revision the user's feedback (shown as the user message). */
  prompt: string
  mode: UiMode
  revise: { previous_job_id: string } | null
  /** The review this was launched from by Revise or Re-run (plan 09 §4.3); null otherwise. */
  sourceReviewJobId: string | null
  /** Typed in the request box (clears it on success). */
  typed?: boolean
}

export interface Turn extends AgentRequestInput {
  jobId: string
}

export const DRAFTING_MESSAGE =
  'Drafting a proposal… you can keep editing; edits made now will mark the proposal out of date.'

export function AgentTurn({
  projectId,
  turn,
  canSend,
  sourceRunning,
  send,
  onDiscard,
}: {
  projectId: string
  turn: Turn
  canSend: (mode: UiMode) => boolean
  sourceRunning: boolean
  send: (request: AgentRequestInput) => void
  onDiscard: () => void
}) {
  const queryClient = useQueryClient()
  const job = useJob(turn.jobId).data
  const project = useProject(projectId).data
  const { undo, isPending: undoing } = useUndoRedo(projectId)
  const setAgentRunning = useEditorStore((s) => s.setAgentRunning)
  const setAgentJobActive = useEditorStore((s) => s.setAgentJobActive)
  const openReviewJobId = useEditorStore((s) => s.openReviewJobId)
  const applying = useEditorStore((s) => s.applyingJobId !== null)
  const active = !job || isJobActive(job)
  const plan = turn.mode === 'plan'
  const [elapsed, setElapsed] = useState(0)

  useEffect(() => {
    // One job runs at a time, so each turn writes the shared flags (plan 09 §4.3). Plan jobs
    // don't soft-lock the timeline: they save nothing.
    setAgentJobActive(active)
    if (!plan) setAgentRunning(active)
    if (!active) {
      void queryClient.invalidateQueries({ queryKey: queryKeys.project(projectId) })
      void queryClient.invalidateQueries({ queryKey: queryKeys.history(projectId) })
      return
    }
    const started = Date.now()
    const timer = setInterval(() => setElapsed(Math.round((Date.now() - started) / 1000)), 1000)
    return () => clearInterval(timer)
  }, [active, plan, projectId, queryClient, setAgentRunning, setAgentJobActive])

  const result = agentResultOf(job)
  const reviewable = reviewableProposal(job)
  const hasProposal = reviewable !== null

  // A finished Plan job opens its review only while it still owns it (plan 09 §4.3, P9-k).
  useEffect(() => {
    if (!hasProposal) return
    const { reviewOwnerJobId, openReview } = useEditorStore.getState()
    if (reviewOwnerJobId === turn.jobId) openReview(turn.jobId)
  }, [hasProposal, turn.jobId])

  const undone = useAgentEditUndone(projectId, turn.jobId)
  const status = reviewable && project ? reviewStatus(reviewable, project.version) : null
  const isOpen = openReviewJobId === turn.jobId

  const rerun = (sourceReviewJobId: string | null) =>
    send({ prompt: turn.prompt, mode: turn.mode, revise: turn.revise, sourceReviewJobId })

  /** One-click undo (plan 09 §4.2): an applied result while nothing changed since; a proposal
   * only after Apply, while its applied version is still the latest. */
  const canUndo =
    result?.kind === 'applied'
      ? result.operations.length > 0 && project?.version === result.version
      : result?.kind === 'proposal'
        ? result.applied_version != null && project?.version === result.applied_version
        : false

  const review = () => {
    const { setReviewOwner, openReview } = useEditorStore.getState()
    setReviewOwner(turn.jobId)
    openReview(turn.jobId)
  }

  return (
    <div className="flex flex-col gap-2">
      <div className="flex flex-col items-end gap-1 self-end">
        {plan && (
          <span className="text-[10px] text-muted-foreground">
            {turn.revise ? 'Plan · revision' : 'Plan'}
          </span>
        )}
        <div className="rounded-lg bg-primary px-3 py-2 text-sm text-primary-foreground">{turn.prompt}</div>
      </div>
      {isOpen && reviewable ? (
        <ReviewCard
          projectId={projectId}
          jobId={turn.jobId}
          result={reviewable}
          sourceRunning={sourceRunning}
          canSend={canSend}
          onRerun={() => rerun(turn.jobId)}
          onRevise={(feedback) =>
            send({
              prompt: feedback,
              mode: 'plan',
              revise: { previous_job_id: turn.jobId },
              sourceReviewJobId: turn.jobId,
            })
          }
          onDiscard={onDiscard}
        />
      ) : (
        <div className="flex flex-col gap-2 rounded-lg border bg-card p-3 text-sm">
          {active ? (
            <p className="flex items-center gap-2 text-muted-foreground">
              <Loader2Icon className="size-4 shrink-0 animate-spin" />
              {plan ? DRAFTING_MESSAGE : `Agent is working… ${elapsed}s`}
            </p>
          ) : result ? (
            <>
              {undone && (
                <p className="flex items-center gap-2 text-xs text-muted-foreground">
                  <Badge variant="secondary">Undone</Badge> This edit is no longer on the timeline.
                </p>
              )}
              {status === 'applied' && !undone && (
                <Badge variant="secondary" className="self-start">
                  Applied
                </Badge>
              )}
              {status === 'out_of_date' && (
                <Badge variant="outline" className="self-start">
                  Out of date
                </Badge>
              )}
              <p className={cn('whitespace-pre-wrap', undone && 'text-muted-foreground')}>{result.reply}</p>
              {result.kind === 'proposal_unsupported' && (
                <p className="text-xs text-muted-foreground">This proposal can’t be reviewed.</p>
              )}
              <OperationList
                operations={
                  result.kind === 'applied'
                    ? result.operations
                    : result.kind === 'proposal'
                      ? (result.proposal?.operations ?? [])
                      : []
                }
                struck={undone}
              />
              <div className="flex flex-wrap gap-2">
                {reviewable && status !== 'applied' && (
                  <Button variant="outline" size="xs" disabled={applying} onClick={review}>
                    <EyeIcon /> Review
                  </Button>
                )}
                {(result.kind === 'proposal_unsupported' || status === 'out_of_date') && (
                  <Button
                    variant="outline"
                    size="xs"
                    disabled={!canSend(turn.mode) || applying}
                    onClick={() => rerun(null)}
                  >
                    <RotateCcwIcon /> Re-run
                  </Button>
                )}
                {canUndo && (
                  <Button variant="outline" size="xs" disabled={undoing} onClick={undo}>
                    <Undo2Icon /> Undo agent edit
                  </Button>
                )}
              </div>
            </>
          ) : (
            <>
              <p className="text-destructive">{agentErrorMessage(job?.error?.code as string | undefined)}</p>
              <Button
                variant="outline"
                size="xs"
                className="self-start"
                // Retry keeps the submitted mode and revision, not the current toggle.
                disabled={!canSend(turn.mode)}
                onClick={() =>
                  send({
                    prompt: turn.prompt,
                    mode: turn.mode,
                    revise: turn.revise,
                    sourceReviewJobId: turn.sourceReviewJobId,
                  })
                }
              >
                <RotateCcwIcon /> Retry
              </Button>
            </>
          )}
        </div>
      )}
    </div>
  )
}

/**
 * Whether the agent's edit group was undone (BUG-001). The history entry is matched by job id:
 * `applied: false` means undone; an entry that was seen and then disappeared was undone and its
 * redo branch discarded by a later edit. Redo makes it applied again.
 */
function useAgentEditUndone(projectId: string, jobId: string): boolean {
  const entry = useHistory(projectId).data?.find((e) => e.agent_job_id === jobId)
  const [seen, setSeen] = useState(false)
  if (entry && !seen) setSeen(true) // adjust state while rendering, not in an effect
  return entry ? !entry.applied : seen
}
