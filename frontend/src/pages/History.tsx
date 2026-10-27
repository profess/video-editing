import { useQuery } from '@tanstack/react-query'
import { Link } from 'react-router-dom'
import { api } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { Badge } from '@/components/ui/badge'
import { Card, CardContent } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from '@/components/ui/table'

const MODE_LABEL: Record<string, string> = { ranked: 'Ranked', practice: 'Practice', creative: 'Creative' }

export function HistoryPage() {
  const matches = useQuery({ queryKey: ['my-matches'], queryFn: () => api.myMatches() })
  return (
    <div className="flex flex-col gap-6">
      <h1 className="font-heading text-2xl font-semibold tracking-tight">Your matches</h1>
      {matches.isPending && <Skeleton className="h-64" />}
      {matches.isError && <ErrorAlert error={matches.error} onRetry={() => matches.refetch()} />}
      {matches.data && matches.data.length === 0 && (
        <p className="text-muted-foreground">No matches yet.</p>
      )}
      {matches.data && matches.data.length > 0 && (
        <Card>
          <CardContent>
            <Table>
              <TableHeader>
                <TableRow>
                  <TableHead>Task</TableHead>
                  <TableHead>Mode</TableHead>
                  <TableHead>Opponent</TableHead>
                  <TableHead>Result</TableHead>
                  <TableHead className="text-right">Score</TableHead>
                  <TableHead className="text-right">Rating</TableHead>
                </TableRow>
              </TableHeader>
              <TableBody>
                {matches.data.map((m) => (
                  <TableRow key={m.id}>
                    <TableCell>
                      <Link className="hover:underline" to={`/matches/${m.id}`}>
                        {m.task_title}
                      </Link>
                    </TableCell>
                    <TableCell>{MODE_LABEL[m.mode] ?? m.mode}</TableCell>
                    <TableCell>
                      {m.opponent ?? '—'} {m.opponent_is_bot && <Badge variant="outline">bot</Badge>}
                    </TableCell>
                    <TableCell>{m.result ?? m.status.replace('_', ' ')}</TableCell>
                    <TableCell className="text-right tabular-nums">
                      {m.final_score === null ? '—' : `${Math.round(m.final_score * 100)}%`}
                    </TableCell>
                    <TableCell className="text-right tabular-nums">
                      {m.elo_delta === null ? '—' : m.elo_delta > 0 ? `+${m.elo_delta}` : m.elo_delta}
                    </TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          </CardContent>
        </Card>
      )}
    </div>
  )
}
