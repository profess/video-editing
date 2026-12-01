import { useMutation, useQueryClient } from '@tanstack/react-query'
import { BotIcon, Loader2Icon, RotateCcwIcon, SendIcon, Undo2Icon } from 'lucide-react'
import { useEffect, useRef, useState } from 'react'
import { toast } from 'sonner'

import { isJobActive, useEditorStore, useJob, useProject, useUndoRedo } from '@/features/editor/model'
import { useHistory } from '@/features/history'
import { api, unwrap } from '@/shared/api/client'
import { queryKeys } from '@/shared/api/queryKeys'
import { describeOperation } from '@/shared/lib/describe'
import { cn } from '@/shared/lib/utils'
import { Badge } from '@/shared/ui/badge'
import { Button } from '@/shared/ui/button'
import { Kbd } from '@/shared/ui/kbd'
import { ScrollArea } from '@/shared/ui/scroll-area'
import { Textarea } from '@/shared/ui/textarea'

import { agentErrorMessage } from './agentErrors'

const EXAMPLES = [
  'Trim the first 5 seconds',
  'Remove everything between 0:10 and 0:20',
  "Add a title that says 'Intro' for the first 3 seconds",
]

interface Turn {
  id: string
  prompt: string
  jobId: string
}

export function AgentPanel({ projectId }: { projectId: string }) {
  const project = useProject(projectId).data
  const [prompt, setPrompt] = useState('')
  const [turns, setTurns] = useState<Turn[]>([])
  const bottom = useRef<HTMLDivElement>(null)

  const start = useMutation({
    mutationFn: (text: string) =>
      unwrap(
        api.POST('/projects/{project_id}/agent', {
          params: { path: { project_id: projectId } },
          body: { base_version: project!.version, prompt: text },
        }),
      ),
    onSuccess: ({ job_id }, text) => {
      setTurns((prev) => [...prev, { id: job_id, prompt: text, jobId: job_id }])
      setPrompt('')
      // Keep the new turn in view once it has rendered.
      requestAnimationFrame(() => bottom.current?.scrollIntoView({ block: 'end' }))
    },
    onError: (error) => toast.error(error.message),
  })

  const running = useEditorStore((s) => s.agentRunning)
  const submit = (text = prompt) => {
    if (!text.trim() || start.isPending || running || !project) return
    start.mutate(text.trim())
  }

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
                Describe a change. The agent edits the timeline and you can undo it in one step.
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
            <AgentTurn key={turn.id} projectId={projectId} turn={turn} onRetry={() => submit(turn.prompt)} />
          ))}
          <div ref={bottom} />
        </div>
      </ScrollArea>
      <form
        className="flex flex-col gap-2 border-t p-3"
        onSubmit={(event) => {
          event.preventDefault()
          submit()
        }}
      >
        <Textarea
          value={prompt}
          rows={3}
          maxLength={2000}
          placeholder="e.g. Cut the first 5 seconds and add a title"
          aria-label="Agent request"
          onChange={(event) => setPrompt(event.target.value)}
          onKeyDown={(event) => {
            if (event.key === 'Enter' && (event.metaKey || event.ctrlKey)) {
              event.preventDefault()
              submit()
            }
          }}
        />
        <div className="flex items-center justify-between">
          <span className="text-[11px] text-muted-foreground">
            <Kbd>⌘</Kbd>
            <Kbd>Enter</Kbd> to send
          </span>
          <Button type="submit" size="sm" disabled={!prompt.trim() || start.isPending || running || !project}>
            {start.isPending || running ? <Loader2Icon className="animate-spin" /> : <SendIcon />}
            Send
          </Button>
        </div>
      </form>
    </div>
  )
}

function AgentTurn({ projectId, turn, onRetry }: { projectId: string; turn: Turn; onRetry: () => void }) {
  const queryClient = useQueryClient()
  const job = useJob(turn.jobId).data
  const project = useProject(projectId).data
  const { undo, isPending: undoing } = useUndoRedo(projectId)
  const setAgentRunning = useEditorStore((s) => s.setAgentRunning)
  const active = !job || isJobActive(job)
  const [elapsed, setElapsed] = useState(0)

  useEffect(() => {
    setAgentRunning(active)
    if (!active) {
      void queryClient.invalidateQueries({ queryKey: queryKeys.project(projectId) })
      void queryClient.invalidateQueries({ queryKey: queryKeys.history(projectId) })
      return
    }
    const started = Date.now()
    const timer = setInterval(() => setElapsed(Math.round((Date.now() - started) / 1000)), 1000)
    return () => clearInterval(timer)
  }, [active, projectId, queryClient, setAgentRunning])

  const result = job?.status === 'succeeded' ? (job.result as unknown as AgentResult) : null
  // One-click undo is offered only while the agent's edit is still the latest change.
  const canUndo = result !== null && result.operations.length > 0 && project?.version === result.version
  const undone = useAgentEditUndone(projectId, turn.jobId)

  return (
    <div className="flex flex-col gap-2">
      <div className="self-end rounded-lg bg-primary px-3 py-2 text-sm text-primary-foreground">
        {turn.prompt}
      </div>
      <div className="flex flex-col gap-2 rounded-lg border bg-card p-3 text-sm">
        {active ? (
          <p className="flex items-center gap-2 text-muted-foreground">
            <Loader2Icon className="size-4 animate-spin" /> Agent is working… {elapsed}s
          </p>
        ) : result ? (
          <>
            {undone && (
              <p className="flex items-center gap-2 text-xs text-muted-foreground">
                <Badge variant="secondary">Undone</Badge> This edit is no longer on the timeline.
              </p>
            )}
            <p className={cn('whitespace-pre-wrap', undone && 'text-muted-foreground')}>{result.reply}</p>
            {result.operations.length > 0 && (
              <ul
                className={cn(
                  'list-disc space-y-0.5 pl-4 text-xs text-muted-foreground',
                  undone && 'line-through',
                )}
              >
                {result.operations.map((operation, index) => (
                  <li key={index}>{describeOperation(operation.op, operation.params)}</li>
                ))}
              </ul>
            )}
            {canUndo && (
              <Button variant="outline" size="xs" className="self-start" disabled={undoing} onClick={undo}>
                <Undo2Icon /> Undo agent edit
              </Button>
            )}
          </>
        ) : (
          <>
            <p className="text-destructive">{agentErrorMessage(job?.error?.code as string | undefined)}</p>
            <Button variant="outline" size="xs" className="self-start" onClick={onRetry}>
              <RotateCcwIcon /> Retry
            </Button>
          </>
        )}
      </div>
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

interface AgentResult {
  reply: string
  version: number
  operations: { op: string; params: Record<string, unknown>; created_ids: string[] }[]
}
