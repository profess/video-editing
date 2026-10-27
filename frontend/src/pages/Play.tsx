import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { useState } from 'react'
import { Navigate, useNavigate, useParams } from 'react-router-dom'
import { api } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { PromptEditor } from '@/components/PromptEditor'
import { Badge } from '@/components/ui/badge'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'

export function PlayPage() {
  const matchId = Number(useParams().matchId)
  const navigate = useNavigate()
  const queryClient = useQueryClient()
  const [prompt, setPrompt] = useState('')

  const match = useQuery({ queryKey: ['match', matchId], queryFn: () => api.match(matchId) })
  const submit = useMutation({
    mutationFn: () => api.submit(matchId, prompt),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['match', matchId] })
      navigate(`/matches/${matchId}`)
    },
  })

  if (match.isPending) return <Skeleton className="h-96" />
  if (match.isError) return <ErrorAlert error={match.error} onRetry={() => match.refetch()} />
  if (match.data.status !== 'writing') return <Navigate to={`/matches/${matchId}`} replace />

  const task = match.data.task
  return (
    <div className="grid gap-6 lg:grid-cols-2">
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

      <div className="flex flex-col gap-4">
        <PromptEditor
          value={prompt}
          onChange={setPrompt}
          onSubmit={() => submit.mutate()}
          submitting={submit.isPending}
          maxChars={match.data.task.max_prompt_chars}
        />
        {match.data.task.max_prompt_chars < match.data.task.instructions.length && (
          <p className="text-xs text-muted-foreground">
            The instructions are longer than your {match.data.task.max_prompt_chars}-character budget, so you can't
            paste them. Tell the model only what it would otherwise get wrong.
          </p>
        )}
        {submit.isError && <ErrorAlert error={submit.error} />}
      </div>
    </div>
  )
}
