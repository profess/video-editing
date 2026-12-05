import { useQueryClient } from '@tanstack/react-query'
import { CheckIcon, MessageSquareIcon, RotateCcwIcon, XIcon } from 'lucide-react'
import { useEffect, useMemo, useRef, useState } from 'react'

import {
  closeAppliedReview,
  diffDocuments,
  reviewStatus,
  useApplyProposal,
  useAssets,
  useEditorStore,
  useProject,
  type DocumentChange,
  type ReviewableProposal,
  type ReviewView,
} from '@/features/editor/model'
import { queryKeys } from '@/shared/api/queryKeys'
import { formatShort } from '@/shared/lib/time'
import { Badge } from '@/shared/ui/badge'
import { Button } from '@/shared/ui/button'
import { Textarea } from '@/shared/ui/textarea'
import { ToggleGroup, ToggleGroupItem } from '@/shared/ui/toggle-group'

import type { UiMode } from './agentMode'
import { OperationList } from './OperationList'

/**
 * The open review (plan 09 §4.3): the agent's reply, the Current | Proposed switch, the changes
 * list, the operations, and Apply / Revise / Discard (and Re-run once it can't be applied).
 * Rendered in the open review's own turn; one per editor.
 */
export function ReviewCard({
  projectId,
  jobId,
  result,
  sourceRunning,
  canSend,
  onRerun,
  onRevise,
  onDiscard,
}: {
  projectId: string
  jobId: string
  result: ReviewableProposal
  /** A Revise or Re-run launched from this review is running. */
  sourceRunning: boolean
  canSend: (mode: UiMode) => boolean
  onRerun: () => void
  onRevise: (feedback: string) => void
  onDiscard: () => void
}) {
  const queryClient = useQueryClient()
  const projectQuery = useProject(projectId)
  const project = projectQuery.data
  const settled = !projectQuery.isFetching
  const view = useEditorStore((s) => s.reviewView)
  const setReviewView = useEditorStore((s) => s.setReviewView)
  const agentRunning = useEditorStore((s) => s.agentRunning)
  const applyingJobId = useEditorStore((s) => s.applyingJobId)
  const applying = applyingJobId !== null
  const { apply } = useApplyProposal(projectId)
  const [unapplyable, setUnapplyable] = useState(false)
  const [revising, setRevising] = useState(false)
  const [feedback, setFeedback] = useState('')
  const card = useRef<HTMLDivElement>(null)
  const status = project ? reviewStatus(result, project.version) : null
  const outOfDate = status === 'out_of_date'

  useEffect(() => {
    card.current?.scrollIntoView({ block: 'nearest' }) // the card mounts once per open review
  }, [])

  // The cache is behind the proposal (an edit from another tab): refetch before deciding.
  useEffect(() => {
    if (status === 'behind' && settled) {
      void queryClient.invalidateQueries({ queryKey: queryKeys.project(projectId) })
    }
  }, [status, settled, projectId, queryClient])

  // Out of date: back to Current; check once whether an Apply whose response was lost landed.
  const checkedJob = useRef(false)
  useEffect(() => {
    if (!outOfDate || !settled) return
    setReviewView('current')
    if (!checkedJob.current) {
      checkedJob.current = true
      void queryClient.refetchQueries({ queryKey: queryKeys.job(jobId) })
    }
  }, [outOfDate, settled, jobId, queryClient, setReviewView])

  // Applied elsewhere (another tab, or a lost response): close like after a successful Apply.
  // Our own Apply closes the review itself once the project refetch has settled.
  useEffect(() => {
    if (status === 'applied' && settled && applyingJobId === null)
      closeAppliedReview(project?.document, jobId)
  }, [status, settled, applyingJobId, project, jobId])

  const changes = useMemo(
    () => diffDocuments(result.proposal.document_before, result.proposal.document_after),
    [result.proposal],
  )
  const hiddenCount = changes.filter((c) => c.hidden).length

  const onApply = async () => {
    const outcome = await apply(jobId)
    if (outcome === 'unapplyable') {
      setUnapplyable(true)
      useEditorStore.getState().setReviewView('current')
    }
  }
  const sendFeedback = () => {
    if (!feedback.trim()) return
    onRevise(feedback.trim())
    setFeedback('')
    setRevising(false)
  }

  return (
    <div
      ref={card}
      className="flex flex-col gap-3 rounded-lg border border-sky-500/60 bg-card p-3 text-sm"
      aria-label="Proposal review"
      role="region"
    >
      <div className="flex items-center gap-2">
        <Badge variant="secondary">Proposal</Badge>
        {outOfDate && <Badge variant="outline">Out of date</Badge>}
      </div>
      <p className="whitespace-pre-wrap">{result.reply}</p>
      {outOfDate && (
        <p className="text-xs text-muted-foreground">
          The project changed after this proposal was made, so it can’t be applied. Re-run or revise it.
        </p>
      )}
      {unapplyable && <p className="text-xs text-destructive">This proposal can’t be applied.</p>}

      <div className="flex flex-wrap items-center gap-2">
        <ToggleGroup
          type="single"
          variant="outline"
          size="sm"
          aria-label="Review view"
          value={view}
          disabled={outOfDate || agentRunning || applying}
          onValueChange={(value) => value && setReviewView(value as ReviewView)}
          className={view === 'current' && !outOfDate ? 'ring-2 ring-sky-500/50' : undefined}
        >
          <ToggleGroupItem value="current" className="h-6 px-2 text-[11px]">
            Current
          </ToggleGroupItem>
          <ToggleGroupItem value="proposed" className="h-6 px-2 text-[11px]">
            Proposed
          </ToggleGroupItem>
        </ToggleGroup>
        {hiddenCount > 0 && (
          <span className="text-[11px] text-muted-foreground">
            {hiddenCount} {hiddenCount === 1 ? 'change' : 'changes'} on hidden tracks
          </span>
        )}
      </div>

      <ChangesList changes={changes} projectId={projectId} />
      <OperationList operations={result.proposal.operations} />

      {revising ? (
        <div className="flex flex-col gap-2">
          <Textarea
            autoFocus
            rows={2}
            maxLength={2000}
            value={feedback}
            aria-label="Revision feedback"
            placeholder="e.g. Keep the pause after the joke"
            onChange={(event) => setFeedback(event.target.value)}
            onKeyDown={(event) => {
              if (event.key === 'Enter' && (event.metaKey || event.ctrlKey)) {
                event.preventDefault()
                sendFeedback()
              }
            }}
          />
          <div className="flex gap-2">
            <Button
              size="xs"
              disabled={!feedback.trim() || !canSend('plan') || applying}
              onClick={sendFeedback}
            >
              Send
            </Button>
            <Button size="xs" variant="ghost" onClick={() => setRevising(false)}>
              Cancel
            </Button>
          </div>
        </div>
      ) : (
        <div className="flex flex-wrap gap-2">
          <Button
            size="xs"
            disabled={status !== 'current' || unapplyable || applying || sourceRunning}
            onClick={() => void onApply()}
          >
            <CheckIcon /> Apply
          </Button>
          <Button
            size="xs"
            variant="outline"
            disabled={applying || sourceRunning || !canSend('plan')}
            onClick={() => setRevising(true)}
          >
            <MessageSquareIcon /> Revise
          </Button>
          {(outOfDate || unapplyable) && (
            <Button size="xs" variant="outline" disabled={applying || !canSend('plan')} onClick={onRerun}>
              <RotateCcwIcon /> Re-run
            </Button>
          )}
          <Button size="xs" variant="ghost" disabled={applying} onClick={onDiscard}>
            <XIcon /> Discard
          </Button>
        </div>
      )}
    </div>
  )
}

const CHANGE_LABEL: Record<DocumentChange['change'], string> = {
  created: 'Added',
  removed: 'Removed',
  changed: 'Changed',
  moved: 'Moved',
}

function ChangesList({ changes, projectId }: { changes: DocumentChange[]; projectId: string }) {
  const assets = useAssets(projectId).data
  if (changes.length === 0) return null
  const name = (change: DocumentChange) =>
    change.item === 'text'
      ? `text “${change.text ?? ''}”`
      : `clip ${assets?.find((a) => a.id === change.assetId)?.original_filename ?? ''}`.trim()
  return (
    <ul aria-label="Changes" className="flex flex-col gap-1 text-xs">
      {changes.map((change) => (
        <li key={change.id} className="flex flex-wrap items-center gap-1.5">
          <Badge variant="outline" className="px-1 py-0 text-[10px]">
            {CHANGE_LABEL[change.change]}
          </Badge>
          <span>
            {name(change)} · {change.track} · {formatShort(change.timelineStartMs)}
            {change.alsoMoved && ' (changed, moved)'}
          </span>
          {change.hidden && <span className="text-muted-foreground">not shown on timeline</span>}
        </li>
      ))}
    </ul>
  )
}
