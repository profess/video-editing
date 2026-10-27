import { useMutation, useQuery } from '@tanstack/react-query'
import { useNavigate } from 'react-router-dom'
import { api } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardAction, CardDescription, CardHeader, CardTitle } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'

export function TasksPage() {
  const navigate = useNavigate()
  const tasks = useQuery({ queryKey: ['tasks'], queryFn: api.tasks })
  const start = useMutation({
    mutationFn: api.createMatch,
    onSuccess: (match) => navigate(`/play/${match.id}`),
  })

  return (
    <div className="flex flex-col gap-6">
      <div>
        <h1 className="font-heading text-2xl font-semibold tracking-tight">Practice</h1>
        <p className="text-muted-foreground">
          Pick a task, write a prompt, and see how it does on hidden test cases. Practice matches don't affect your
          rating.
        </p>
      </div>

      {start.isError && <ErrorAlert error={start.error} />}

      {tasks.isPending && (
        <div className="flex flex-col gap-3">
          <Skeleton className="h-20" />
          <Skeleton className="h-20" />
        </div>
      )}
      {tasks.isError && <ErrorAlert error={tasks.error} onRetry={() => tasks.refetch()} />}
      {tasks.data?.length === 0 && <p className="text-muted-foreground">No tasks available yet.</p>}

      <div className="flex flex-col gap-3">
        {tasks.data?.map((task) => (
          <Card key={task.id}>
            <CardHeader>
              <CardTitle>{task.title}</CardTitle>
              <CardDescription className="flex gap-2">
                <Badge variant="secondary">{task.category}</Badge>
                <Badge variant="outline">difficulty {task.difficulty}</Badge>
              </CardDescription>
              <CardAction>
                <Button
                  onClick={() => start.mutate(task.id)}
                  disabled={start.isPending && start.variables === task.id}
                >
                  {start.isPending && start.variables === task.id ? 'Starting…' : 'Practice'}
                </Button>
              </CardAction>
            </CardHeader>
          </Card>
        ))}
      </div>
    </div>
  )
}
