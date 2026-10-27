import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { useCallback, useEffect, useRef, useState } from 'react'
import { Navigate, useNavigate, useParams } from 'react-router-dom'
import { api } from '@/api/client'
import { CountdownTimer } from '@/components/CountdownTimer'
import { OpponentPanel } from '@/components/OpponentPanel'
import { ErrorAlert } from '@/components/ErrorAlert'
import { PromptEditor } from '@/components/PromptEditor'
import { Badge } from '@/components/ui/badge'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'
import { useMatchRoom } from '@/lib/useMatchRoom'
import { cn } from '@/lib/utils'

export function PlayPage() {
  const matchId = Number(useParams().matchId)
  const navigate = useNavigate()
  const queryClient = useQueryClient()
  // null until the player types; until then the saved draft (if any) is shown.
  const [edited, setEdited] = useState<string | null>(null)

  const match = useQuery({ queryKey: ['match', matchId], queryFn: () => api.match(matchId) })
  const live = useMatchRoom(matchId)
  const prompt = edited ?? match.data?.prompt ?? ''
  const promptRef = useRef(prompt)
  promptRef.current = prompt

  const submit = useMutation({
    mutationFn: (text: string) => api.submit(matchId, text),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['match', matchId] })
      navigate(`/matches/${matchId}`)
    },
  })

  // Autosave every 10s (plans/07): the server auto-submits the last draft at the deadline, so a closed tab
  // or a dropped connection near the end is not a forfeit.
  const lastSaved = useRef<string | null>(null)
  const writing = match.data?.status === 'writing' && !match.data.submitted
  useEffect(() => {
    if (!writing) return
    const id = setInterval(() => {
      const text = promptRef.current
      if (text === lastSaved.current || text.length > (match.data?.task.max_prompt_chars ?? 0)) return
      lastSaved.current = text
      api.saveDraft(matchId, text).catch(() => {
        lastSaved.current = null // retry on the next tick
      })
    }, 10_000)
    return () => clearInterval(id)
  }, [writing, matchId, match.data?.task.max_prompt_chars])

  const onExpire = useCallback(() => {
    // At 0:00 submit what's there; the server's grace period covers the request. An empty editor is left to
    // the server, which forfeits or voids the match.
    const text = promptRef.current
    if (text.trim() && !submit.isPending) submit.mutate(text)
    else navigate(`/matches/${matchId}`)
  }, [submit, navigate, matchId])

  if (match.isPending) return <Skeleton className="h-96" />
  if (match.isError) return <ErrorAlert error={match.error} onRetry={() => match.refetch()} />
  if (match.data.status !== 'writing' || match.data.submitted) return <Navigate to={`/matches/${matchId}`} replace />

  const task = match.data.task
  const opponent = match.data.opponent
  return (
    <div className="flex flex-col gap-4">
      {match.data.deadline && (
        <div className="flex items-center justify-between rounded-lg border p-3">
          <span className="text-sm text-muted-foreground">
            {match.data.mode === 'ranked' ? 'Ranked' : 'Timed'} · {task.title}
          </span>
          <CountdownTimer deadline={match.data.deadline} serverTime={match.data.server_time} onExpire={onExpire} />
        </div>
      )}
      {/* Arena (plans/16 §5): your prompt · the task · the opponent's live, masked prompt. Stacks on mobile. */}
      <div className={cn('grid gap-6', opponent ? 'lg:grid-cols-3' : 'lg:grid-cols-2')}>
        <div className="flex flex-col gap-4">
          <PromptEditor
            value={prompt}
            onChange={(text) => {
              setEdited(text)
              if (opponent) live.sendDraft(text)
            }}
            onSubmit={() => submit.mutate(prompt)}
            submitting={submit.isPending}
            maxChars={task.max_prompt_chars}
          />
          {task.max_prompt_chars < task.instructions.length && (
            <p className="text-xs text-muted-foreground">
              The instructions are longer than your {task.max_prompt_chars}-character budget, so you can't paste
              them. Tell the model only what it would otherwise get wrong.
            </p>
          )}
          {submit.isError && <ErrorAlert error={submit.error} />}
        </div>

        <Card>
          <CardHeader>
            <CardTitle className="text-xl">{task.title}</CardTitle>
            <div className="flex gap-2">
              <Badge variant="secondary">{task.category}</Badge>
              <Badge variant="outline">{task.hidden_case_count} hidden test cases</Badge>
            </div>
          </CardHeader>
          <CardContent className="flex flex-col gap-4">
            <p className="whitespace-pre-wrap text-sm leading-relaxed">{task.instructions}</p>
            {task.rubric && (
              <div className="flex flex-col gap-2">
                <h3 className="text-sm font-medium">Rubric</h3>
                <ul className="flex flex-col gap-1 text-sm">
                  {task.rubric.map((r) => (
                    <li key={r.criterion} className="flex justify-between gap-4">
                      <span>{r.criterion}</span>
                      <span className="shrink-0 text-muted-foreground tabular-nums">×{r.weight}</span>
                    </li>
                  ))}
                </ul>
              </div>
            )}
            {task.samples.map((sample, i) => (
              <div key={i} className="flex flex-col gap-2">
                <h3 className="text-sm font-medium">Sample input</h3>
                <pre className="overflow-x-auto whitespace-pre-wrap rounded-md bg-muted p-3 text-xs">{sample.input}</pre>
                {sample.expected && (
                  <>
                    <h3 className="text-sm font-medium">Expected output</h3>
                    <pre className="overflow-x-auto rounded-md bg-muted p-3 text-xs">{sample.expected}</pre>
                  </>
                )}
              </div>
            ))}
            <p className="text-xs text-muted-foreground">
              Runs on <code>{match.data.executor_model}</code>.{' '}
              {match.data.opponent
                ? `Your outputs are compared with ${match.data.opponent.username}'s on each hidden case.`
                : "Hidden cases include edge cases the sample doesn't show."}
            </p>
          </CardContent>
        </Card>

        {opponent && (
          <OpponentPanel
            name={opponent.username}
            rating={opponent.rating}
            isBot={opponent.is_bot}
            view={live.opponentView}
            typing={live.opponentTyping}
            submitted={live.opponentSubmitted || Boolean(match.data.opponent_submitted)}
            connected={live.connected}
          />
        )}
      </div>
    </div>
  )
}
