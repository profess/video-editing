import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { useState } from 'react'
import { api, type LabelItem } from '@/api/client'

type Pending = Extract<LabelItem, { done: false }>
import { ErrorAlert } from '@/components/ErrorAlert'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'

// Blind labeling for the evaluation (plans/14 E5/E6): two sides in random order, no names, no system verdict.
export function LabelPanel() {
  const [kind, setKind] = useState<'ranked' | 'creative'>('ranked')
  const queryClient = useQueryClient()
  const item = useQuery({ queryKey: ['label-next', kind], queryFn: () => api.nextLabel(kind) })
  const save = useMutation({
    mutationFn: ({ current, winner }: { current: Pending; winner: 'A' | 'B' | 'tie' }) =>
      api.saveLabel({
        kind: current.kind,
        match_id: current.match_id,
        case_id: current.case_id,
        a_user_id: current.a_user_id,
        b_user_id: current.b_user_id,
        winner,
      }),
    onSuccess: () => queryClient.invalidateQueries({ queryKey: ['label-next', kind] }),
  })
  const pending: Pending | null = item.data && !item.data.done ? item.data : null

  return (
    <Card>
      <CardHeader>
        <CardTitle className="flex items-center justify-between gap-4">
          Label for evaluation
          <span className="flex gap-2">
            {(['ranked', 'creative'] as const).map((k) => (
              <Button key={k} size="sm" variant={k === kind ? 'default' : 'outline'} onClick={() => setKind(k)}>
                {k === 'ranked' ? 'Ranked prompts' : 'Creative outputs'}
              </Button>
            ))}
          </span>
        </CardTitle>
      </CardHeader>
      <CardContent className="flex flex-col gap-4">
        {item.isPending && <Skeleton className="h-40" />}
        {item.isError && <ErrorAlert error={item.error} onRetry={() => item.refetch()} />}
        {item.data && item.data.done && <p className="text-sm text-muted-foreground">Nothing left to label.</p>}
        {pending && (
          <>
            <p className="text-sm text-muted-foreground">
              {pending.task_title}: which {kind === 'ranked' ? 'prompt' : 'output'} is better for this task? You
              aren't shown who wrote it or what the system decided.
            </p>
            {pending.case_input && (
              <pre className="whitespace-pre-wrap rounded-md bg-muted p-3 text-xs">{pending.case_input}</pre>
            )}
            <div className="grid gap-4 md:grid-cols-2">
              {(['A', 'B'] as const).map((side) => (
                <div key={side} className="flex flex-col gap-2">
                  <span className="text-sm font-medium">{side}</span>
                  {/* Untrusted text: plain text, never HTML. */}
                  <pre className="min-h-24 whitespace-pre-wrap rounded-md border p-3 font-mono text-xs">
                    {side === 'A' ? pending.a : pending.b}
                  </pre>
                </div>
              ))}
            </div>
            <div className="flex gap-2">
              {(['A', 'B', 'tie'] as const).map((w) => (
                <Button
                  key={w}
                  variant="outline"
                  disabled={save.isPending}
                  onClick={() => save.mutate({ current: pending, winner: w })}
                >
                  {w === 'tie' ? 'Tie' : `${w} is better`}
                </Button>
              ))}
            </div>
            {save.isError && <ErrorAlert error={save.error} />}
          </>
        )}
      </CardContent>
    </Card>
  )
}
