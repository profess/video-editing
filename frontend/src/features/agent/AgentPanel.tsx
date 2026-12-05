import { useMutation } from '@tanstack/react-query'
import { BotIcon, ListChecksIcon, Loader2Icon, SendIcon } from 'lucide-react'
import { useRef, useState } from 'react'
import { toast } from 'sonner'

import { useEditorStore, useIsProposedView, useProject } from '@/features/editor/model'
import { api, unwrap } from '@/shared/api/client'
import { cn } from '@/shared/lib/utils'
import { Button } from '@/shared/ui/button'
import { Kbd } from '@/shared/ui/kbd'
import { ScrollArea } from '@/shared/ui/scroll-area'
import { Textarea } from '@/shared/ui/textarea'
import { ToggleGroup, ToggleGroupItem } from '@/shared/ui/toggle-group'

import { agentRequestErrorMessage } from './agentErrors'
import {
  MODE_ANNOUNCEMENT,
  MODE_LABEL,
  MODES,
  nextMode,
  readStoredMode,
  requestMode,
  storeMode,
  type UiMode,
} from './agentMode'
import { AgentTurn, type AgentRequestInput, type Turn } from './AgentTurn'

const EXAMPLES = [
  'Trim the first 5 seconds',
  'Remove everything between 0:10 and 0:20',
  "Add a title that says 'Intro' for the first 3 seconds",
]

export function AgentPanel({ projectId }: { projectId: string }) {
  const project = useProject(projectId).data
  const [prompt, setPrompt] = useState('')
  const [mode, setModeState] = useState<UiMode>(readStoredMode)
  const [announcement, setAnnouncement] = useState('')
  const [turns, setTurns] = useState<Turn[]>([])
  const bottom = useRef<HTMLDivElement>(null)
  const jobActive = useEditorStore((s) => s.agentJobActive)
  const proposed = useIsProposedView()

  const setMode = (next: UiMode) => {
    setModeState(next)
    storeMode(next)
    setAnnouncement(MODE_ANNOUNCEMENT[next])
  }

  const start = useMutation({
    mutationFn: (request: AgentRequestInput) =>
      unwrap(
        api.POST('/projects/{project_id}/agent', {
          params: { path: { project_id: projectId } },
          body: {
            base_version: project!.version,
            prompt: request.prompt,
            mode: requestMode(request.mode),
            ...(request.revise ? { revise: request.revise } : {}),
          },
        }),
      ),
    onSuccess: ({ job_id }, request) => {
      setTurns((prev) => [...prev, { ...request, jobId: job_id }])
      // The latest Plan submit owns the single review (plan 09 §4.3, P9-k).
      if (request.mode === 'plan') useEditorStore.getState().setReviewOwner(job_id)
      if (request.typed) setPrompt('')
      // Keep the new turn in view once it has rendered.
      requestAnimationFrame(() => bottom.current?.scrollIntoView({ block: 'end' }))
    },
    onError: (error) => toast.error(agentRequestErrorMessage(error)),
  })

  const busy = start.isPending || jobActive
  /** Whether a request in `sendMode` can be sent now. Normal requests save, so they wait
   * until Current is shown; Plan requests save nothing. */
  const canSend = (sendMode: UiMode) => !busy && !!project && !(sendMode === 'normal' && proposed)
  const send = (request: AgentRequestInput) => {
    if (!request.prompt.trim() || !canSend(request.mode)) return
    start.mutate({ ...request, prompt: request.prompt.trim() })
  }
  const submitTyped = () => send({ prompt, mode, revise: null, sourceReviewJobId: null, typed: true })

  /** Discard: close the review; drop ownership only for the review itself and jobs launched
   * from it (a request typed in the box keeps it). */
  const discard = () => {
    const { openReviewJobId, reviewOwnerJobId, setReviewOwner, openReview } = useEditorStore.getState()
    const owner = turns.find((t) => t.jobId === reviewOwnerJobId)
    if (
      reviewOwnerJobId !== null &&
      (reviewOwnerJobId === openReviewJobId || owner?.sourceReviewJobId === openReviewJobId)
    ) {
      setReviewOwner(null)
    }
    openReview(null)
  }

  const lastTurn = turns.at(-1)
  const normalBlocked = mode === 'normal' && proposed

  return (
    <div className="flex h-full flex-col">
      <ScrollArea className="min-h-0 flex-1">
        <div className="flex flex-col gap-3 p-3">
          {turns.length === 0 && (
            <div className="flex flex-col gap-3 p-2 text-sm text-muted-foreground">
              <p className="flex items-center gap-2 font-medium text-foreground">
                <BotIcon className="size-4" /> Edit with natural language
              </p>
              <p className="text-xs">
                Describe a change. In Normal mode the agent edits the timeline and you can undo it in one
                step; in Plan mode it proposes the edit for you to review first.
              </p>
              <div className="flex flex-col gap-1.5">
                {EXAMPLES.map((example) => (
                  <Button
                    key={example}
                    variant="outline"
                    size="sm"
                    className="h-auto justify-start py-1.5 text-left text-xs font-normal whitespace-normal"
                    onClick={() => setPrompt(example)}
                  >
                    {example}
                  </Button>
                ))}
              </div>
            </div>
          )}
          {turns.map((turn) => (
            <AgentTurn
              key={turn.jobId}
              projectId={projectId}
              turn={turn}
              canSend={canSend}
              // A Revise or Re-run launched from the open review is running (one job at a time,
              // so it is the last turn).
              sourceRunning={jobActive && lastTurn?.sourceReviewJobId === turn.jobId}
              send={send}
              onDiscard={discard}
            />
          ))}
          <div ref={bottom} />
        </div>
      </ScrollArea>
      <form
        className="flex flex-col gap-2 border-t p-3"
        onSubmit={(event) => {
          event.preventDefault()
          submitTyped()
        }}
      >
        <Textarea
          value={prompt}
          rows={3}
          maxLength={2000}
          placeholder="e.g. Cut the first 5 seconds and add a title"
          aria-label="Agent request"
          className={cn(mode === 'plan' && 'border-sky-500 focus-visible:border-sky-500')}
          onChange={(event) => setPrompt(event.target.value)}
          onKeyDown={(event) => {
            if (event.key === 'Enter' && (event.metaKey || event.ctrlKey)) {
              event.preventDefault()
              submitTyped()
            }
            // Shift+Tab switches mode here only: elsewhere it keeps moving focus backward.
            if (event.key === 'Tab' && event.shiftKey && !event.metaKey && !event.ctrlKey && !event.altKey) {
              event.preventDefault()
              setMode(nextMode(mode))
            }
          }}
        />
        <div className="flex items-center justify-between gap-2">
          <div className="flex items-center gap-2 text-[11px] text-muted-foreground">
            <ToggleGroup
              type="single"
              variant="outline"
              size="sm"
              aria-label="Agent mode"
              value={mode}
              onValueChange={(value) => value && setMode(value as UiMode)}
            >
              {MODES.map((m) => (
                <ToggleGroupItem key={m} value={m} className="h-6 px-2 text-[11px]">
                  {m === 'plan' && <ListChecksIcon className="size-3" />}
                  {MODE_LABEL[m]}
                </ToggleGroupItem>
              ))}
            </ToggleGroup>
            <span>
              <Kbd>⇧</Kbd>
              <Kbd>Tab</Kbd> to switch · <Kbd>⌘</Kbd>
              <Kbd>Enter</Kbd> to send
            </span>
          </div>
          <Button type="submit" size="sm" disabled={!prompt.trim() || !canSend(mode)}>
            {busy ? <Loader2Icon className="animate-spin" /> : <SendIcon />}
            {mode === 'plan' ? 'Propose' : 'Send'}
          </Button>
        </div>
        {normalBlocked && (
          <p className="text-[11px] text-muted-foreground">Switch to Current to send a Normal request.</p>
        )}
        <span aria-live="polite" className="sr-only">
          {announcement}
        </span>
      </form>
    </div>
  )
}
