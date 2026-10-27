import { useMutation, useQuery } from '@tanstack/react-query'
import { useState } from 'react'
import { useNavigate } from 'react-router-dom'
import { api, type JudgeVersion, type TaskSummary } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardAction, CardDescription, CardHeader, CardTitle } from '@/components/ui/card'
import { Label } from '@/components/ui/label'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { Skeleton } from '@/components/ui/skeleton'

export function TasksPage() {
  const navigate = useNavigate()
  const me = useQuery({ queryKey: ['me'], queryFn: api.me })
  const tasks = useQuery({ queryKey: ['tasks'], queryFn: api.tasks })
  const [judgeVersion, setJudgeVersion] = useState<JudgeVersion>('v1')
  const start = useMutation({
    mutationFn: (task: TaskSummary) =>
      api.createMatch(task.id, task.mode === 'creative' && me.data?.is_admin ? judgeVersion : undefined),
    onSuccess: (match) => navigate(`/play/${match.id}`),
  })

  const scored = tasks.data?.filter((t) => t.mode === 'ranked') ?? []
  const creative = tasks.data?.filter((t) => t.mode === 'creative') ?? []

  const renderTask = (task: TaskSummary) => {
    const pending = start.isPending && start.variables?.id === task.id
    return (
      <Card key={task.id}>
        <CardHeader>
          <CardTitle>{task.title}</CardTitle>
          <CardDescription className="flex gap-2">
            <Badge variant="secondary">{task.category}</Badge>
            <Badge variant="outline">difficulty {task.difficulty}</Badge>
          </CardDescription>
          <CardAction>
            <Button onClick={() => start.mutate(task)} disabled={pending}>
              {pending ? 'Starting…' : task.mode === 'creative' ? 'Play vs house bot' : 'Practice'}
            </Button>
          </CardAction>
        </CardHeader>
      </Card>
    )
  }

  return (
    <div className="flex flex-col gap-8">
      <Card>
        <CardHeader>
          <CardTitle className="text-xl">Ranked</CardTitle>
          <CardDescription>
            Get matched with a player near your rating (or a bot if nobody's around), same task, 5 minutes. Your
            rating is {me.data?.rating ?? '…'}.
          </CardDescription>
          <CardAction>
            <Button size="lg" onClick={() => navigate('/queue')}>
              Play ranked
            </Button>
          </CardAction>
        </CardHeader>
      </Card>

      <div>
        <h1 className="font-heading text-2xl font-semibold tracking-tight">Practice</h1>
        <p className="text-muted-foreground">
          Write a prompt and see how the model does on hidden test cases. Practice doesn't affect your rating.
        </p>
      </div>

      {start.isError && <ErrorAlert error={start.error} />}
      {tasks.isError && <ErrorAlert error={tasks.error} onRetry={() => tasks.refetch()} />}
      {tasks.isPending && (
        <div className="flex flex-col gap-3">
          <Skeleton className="h-20" />
          <Skeleton className="h-20" />
        </div>
      )}
      {tasks.data?.length === 0 && <p className="text-muted-foreground">No tasks available yet.</p>}

      {scored.length > 0 && (
        <section className="flex flex-col gap-3">
          <div>
            <h2 className="font-heading text-lg font-semibold">Scored tasks</h2>
            <p className="text-sm text-muted-foreground">Exact answers, checked by code.</p>
          </div>
          {scored.map(renderTask)}
        </section>
      )}

      {creative.length > 0 && (
        <section className="flex flex-col gap-3">
          <div className="flex flex-wrap items-end justify-between gap-4">
            <div>
              <h2 className="font-heading text-lg font-semibold">Creative tasks</h2>
              <p className="text-sm text-muted-foreground">
                Open-ended writing, judged head-to-head against the house bot by an AI judge.
              </p>
            </div>
            {me.data?.is_admin && (
              // Admin-only: run the naive v0 judge for the prompt-injection before/after demo.
              <div className="flex items-center gap-2">
                <Label htmlFor="judge-version" className="text-sm text-muted-foreground">
                  Judge
                </Label>
                <Select value={judgeVersion} onValueChange={(v) => setJudgeVersion(v as JudgeVersion)}>
                  <SelectTrigger id="judge-version" className="w-48">
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    <SelectItem value="v1">v1 — protected</SelectItem>
                    <SelectItem value="v0">v0 — naive (demo only)</SelectItem>
                  </SelectContent>
                </Select>
              </div>
            )}
          </div>
          {creative.map(renderTask)}
        </section>
      )}
    </div>
  )
}
