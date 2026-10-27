import { useQuery } from '@tanstack/react-query'
import { useState } from 'react'
import { Link } from 'react-router-dom'
import { api, type BotLine, type LeaderboardRow } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Skeleton } from '@/components/ui/skeleton'
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from '@/components/ui/table'

type Row = { kind: 'player'; row: LeaderboardRow } | { kind: 'bot'; bot: BotLine }

// Bots are not ranked; they sit in the table as reference lines at their fixed rating (plans/09).
function withBotLines(players: LeaderboardRow[], bots: BotLine[]): Row[] {
  const rows: Row[] = []
  const pending = [...bots].sort((a, b) => b.rating - a.rating)
  for (const row of players) {
    while (pending.length && pending[0].rating > row.rating) rows.push({ kind: 'bot', bot: pending.shift()! })
    rows.push({ kind: 'player', row })
  }
  return rows.concat(pending.map((bot) => ({ kind: 'bot' as const, bot })))
}

export function LeaderboardPage() {
  const [cursor, setCursor] = useState(0)
  const board = useQuery({ queryKey: ['leaderboard', cursor], queryFn: () => api.leaderboard(cursor) })

  return (
    <div className="flex flex-col gap-6">
      <h1 className="font-heading text-2xl font-semibold tracking-tight">Leaderboard</h1>
      {board.isPending && <Skeleton className="h-64" />}
      {board.isError && <ErrorAlert error={board.error} onRetry={() => board.refetch()} />}
      {board.data && (
        <Card>
          <CardHeader>
            <CardTitle className="text-base font-normal text-muted-foreground">
              Players with at least {board.data.min_games} ranked games. Bots are shown for reference and never
              ranked.
            </CardTitle>
          </CardHeader>
          <CardContent>
            {board.data.players.length === 0 && (
              <p className="mb-4 text-sm text-muted-foreground">
                Nobody has played {board.data.min_games} ranked games yet. Be the first.
              </p>
            )}
            {(board.data.players.length > 0 || board.data.bots.length > 0) && (
              <Table>
                <TableHeader>
                  <TableRow>
                    <TableHead className="w-12">#</TableHead>
                    <TableHead>Player</TableHead>
                    <TableHead className="text-right">Rating</TableHead>
                    <TableHead className="text-right">W / D / L</TableHead>
                  </TableRow>
                </TableHeader>
                <TableBody>
                  {withBotLines(board.data.players, cursor === 0 ? board.data.bots : []).map((r) =>
                    r.kind === 'player' ? (
                      <TableRow key={r.row.username}>
                        <TableCell className="tabular-nums">{r.row.rank}</TableCell>
                        <TableCell>
                          <Link className="hover:underline" to={`/u/${r.row.username}`}>
                            {r.row.username}
                          </Link>
                        </TableCell>
                        <TableCell className="text-right tabular-nums">{r.row.rating}</TableCell>
                        <TableCell className="text-right tabular-nums text-muted-foreground">
                          {r.row.wins} / {r.row.draws} / {r.row.losses}
                        </TableCell>
                      </TableRow>
                    ) : (
                      <TableRow key={r.bot.username} className="text-muted-foreground">
                        <TableCell>—</TableCell>
                        <TableCell>
                          {r.bot.username} <Badge variant="outline">bot</Badge>
                        </TableCell>
                        <TableCell className="text-right tabular-nums">{r.bot.rating}</TableCell>
                        <TableCell />
                      </TableRow>
                    ),
                  )}
                </TableBody>
              </Table>
            )}
            <div className="mt-4 flex justify-between">
              <Button variant="outline" disabled={cursor === 0} onClick={() => setCursor(Math.max(0, cursor - 50))}>
                Previous
              </Button>
              <Button
                variant="outline"
                disabled={board.data.next_cursor === null}
                onClick={() => board.data.next_cursor !== null && setCursor(board.data.next_cursor)}
              >
                Next
              </Button>
            </div>
          </CardContent>
        </Card>
      )}
    </div>
  )
}
