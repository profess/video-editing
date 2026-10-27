import { useQuery } from '@tanstack/react-query'
import { useParams } from 'react-router-dom'
import { api } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { RatingChart } from '@/components/RatingChart'
import { Badge } from '@/components/ui/badge'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'

const START_RATING = 1200

export function ProfilePage() {
  const username = useParams().username ?? ''
  const profile = useQuery({ queryKey: ['profile', username], queryFn: () => api.profile(username) })

  if (profile.isPending) return <Skeleton className="h-80" />
  if (profile.isError) return <ErrorAlert error={profile.error} onRetry={() => profile.refetch()} />
  const p = profile.data
  return (
    <div className="flex flex-col gap-6">
      <div className="flex flex-wrap items-baseline gap-3">
        <h1 className="font-heading text-2xl font-semibold tracking-tight">{p.username}</h1>
        {p.is_bot && <Badge variant="outline">bot</Badge>}
      </div>
      <div className="grid gap-4 sm:grid-cols-3">
        <Stat label="Rating" value={p.rating} />
        <Stat label="Rank" value={p.rank ?? '—'} hint={p.rank === null && !p.is_bot ? 'needs 5 ranked games' : undefined} />
        <Stat label="W / D / L" value={`${p.wins} / ${p.draws} / ${p.losses}`} />
      </div>
      <Card>
        <CardHeader>
          <CardTitle>Rating over time</CardTitle>
        </CardHeader>
        <CardContent>
          {p.history.length === 0 ? (
            <p className="text-sm text-muted-foreground">No rated matches yet.</p>
          ) : (
            <RatingChart points={p.history} start={START_RATING} />
          )}
        </CardContent>
      </Card>
    </div>
  )
}

function Stat({ label, value, hint }: { label: string; value: string | number; hint?: string }) {
  return (
    <Card>
      <CardContent className="flex flex-col gap-1">
        <span className="text-sm text-muted-foreground">{label}</span>
        <span className="font-heading text-3xl font-semibold tabular-nums">{value}</span>
        {hint && <span className="text-xs text-muted-foreground">{hint}</span>}
      </CardContent>
    </Card>
  )
}
