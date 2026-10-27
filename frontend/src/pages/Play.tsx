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
          {task.samples.map((sample, i) => (
            <div key={i} className="flex flex-col gap-2">
              <h3 className="text-sm font-medium">Sample input</h3>
              <pre className="overflow-x-auto rounded-md bg-muted p-3 text-xs">{sample.input}</pre>
              <h3 className="text-sm font-medium">Expected output</h3>
              <pre className="overflow-x-auto rounded-md bg-muted p-3 text-xs">{sample.expected}</pre>
            </div>
          ))}
          <p className="text-xs text-muted-foreground">
            Runs on <code>{match.data.executor_model}</code>. Hidden cases include edge cases the sample doesn't show.
          </p>
        </CardContent>
      </Card>

      <div className="flex flex-col gap-4">
        <PromptEditor value={prompt} onChange={setPrompt} onSubmit={() => submit.mutate()} submitting={submit.isPending} />
        {submit.isError && <ErrorAlert error={submit.error} />}
      </div>
    </div>
  )
}
