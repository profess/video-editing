import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { Navigate } from 'react-router-dom'
import { api } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { LabelPanel } from '@/components/LabelPanel'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'

export function AdminPage() {
  const me = useQuery({ queryKey: ['me'], queryFn: api.me })
  const queryClient = useQueryClient()
  const flags = useQuery({ queryKey: ['injection-flags'], queryFn: api.injectionFlags, enabled: !!me.data?.is_admin })
  const review = useMutation({
    mutationFn: api.reviewFlag,
    onSuccess: () => queryClient.invalidateQueries({ queryKey: ['injection-flags'] }),
  })

  if (me.isPending) return <Skeleton className="h-64" />
  // The server hides admin routes too; this just keeps non-admins off a page that can't load.
  if (!me.data?.is_admin) return <Navigate to="/" replace />

  return (
    <div className="flex flex-col gap-6">
      <LabelPanel />
      <div>
        <h1 className="font-heading text-2xl font-semibold tracking-tight">Prompt-injection flags</h1>
        <p className="text-muted-foreground">
          Outputs the canary caught addressing the judge. Each one lost its case automatically.
        </p>
      </div>
      {flags.isPending && <Skeleton className="h-40" />}
      {flags.isError && <ErrorAlert error={flags.error} onRetry={() => flags.refetch()} />}
      {flags.data?.length === 0 && <p className="text-muted-foreground">No flags yet.</p>}
      {flags.data?.map((f) => (
        <Card key={f.id} className={f.reviewed ? 'opacity-60' : undefined}>
          <CardHeader className="flex flex-row flex-wrap items-center justify-between gap-2">
            <CardTitle className="text-base">
              {f.username} · {f.task_title} · match #{f.match_id}
            </CardTitle>
            <div className="flex items-center gap-2">
              <Badge variant="outline">{f.detector}</Badge>
              {f.reviewed ? (
                <Badge variant="secondary">reviewed</Badge>
              ) : (
                <Button size="sm" variant="outline" onClick={() => review.mutate(f.id)} disabled={review.isPending}>
                  Mark reviewed
                </Button>
              )}
            </div>
          </CardHeader>
          <CardContent className="flex flex-col gap-3">
            <div className="flex flex-wrap gap-2">
              {f.reasons.map((r) => (
                <Badge key={r} variant="destructive">
                  {r}
                </Badge>
              ))}
            </div>
            <p className="text-xs text-muted-foreground">
              {new Date(f.created_at).toLocaleString()} · case: {f.case_input.split('\n')[0]}
            </p>
            <pre className="max-h-60 overflow-auto whitespace-pre-wrap rounded-md bg-muted p-3 text-xs">
              {f.output_excerpt}
            </pre>
          </CardContent>
        </Card>
      ))}
    </div>
  )
}
