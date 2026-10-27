import { useQuery } from '@tanstack/react-query'
import { Link, useParams } from 'react-router-dom'
import { api, type Match } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { Alert, AlertDescription, AlertTitle } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Progress } from '@/components/ui/progress'
import { Skeleton } from '@/components/ui/skeleton'
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from '@/components/ui/table'

const POLL_MS = 1500

export function ResultsPage() {
  const matchId = Number(useParams().matchId)
  const match = useQuery({
    queryKey: ['match', matchId],
    queryFn: () => api.match(matchId),
    // Poll only while the backend is still judging.
    refetchInterval: (query) => (query.state.data?.status === 'judging' ? POLL_MS : false),
  })

  if (match.isPending) return <Skeleton className="h-96" />
  if (match.isError) return <ErrorAlert error={match.error} onRetry={() => match.refetch()} />
  return <MatchResults match={match.data} />
}

export function MatchResults({ match }: { match: Match }) {
  return (
    <div className="flex flex-col gap-6">
      <div className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <p className="text-sm text-muted-foreground">Practice · {match.task.title}</p>
          <h1 className="font-heading text-2xl font-semibold tracking-tight">Results</h1>
        </div>
        <Button asChild variant="outline">
          <Link to="/">Back to tasks</Link>
        </Button>
      </div>

      {match.status === 'writing' && (
        <Alert>
          <AlertTitle>Not submitted yet</AlertTitle>
          <AlertDescription>
            <Link className="underline" to={`/play/${match.id}`}>
              Go write your prompt
            </Link>
          </AlertDescription>
        </Alert>
      )}

      {match.status === 'judging' && (
        <Card aria-busy="true">
          <CardHeader>
            <CardTitle>Running your prompt on {match.task.hidden_case_count} hidden cases…</CardTitle>
          </CardHeader>
          <CardContent className="flex flex-col gap-3">
            <Skeleton className="h-2 w-full rounded-full" />
            <p className="text-sm text-muted-foreground">
              This usually takes a few seconds, longer when the model is busy.
            </p>
          </CardContent>
        </Card>
      )}

      {match.status === 'judge_failed' && (
        <Alert variant="destructive">
          <AlertTitle>Match voided</AlertTitle>
          <AlertDescription>
            The model provider failed on too many test cases, so this run was not scored. This isn't your prompt's
            fault — please try again.
          </AlertDescription>
        </Alert>
      )}

      {match.status === 'complete' && match.final_score !== null && <ScoreSummary match={match} />}

      {match.results.length > 0 && <CaseTable match={match} />}

      {match.prompt !== null && (
        <Card>
          <CardHeader>
            <CardTitle>Your prompt ({match.prompt_chars} characters)</CardTitle>
          </CardHeader>
          <CardContent>
            <pre className="whitespace-pre-wrap rounded-md bg-muted p-3 text-sm">{match.prompt}</pre>
          </CardContent>
        </Card>
      )}
    </div>
  )
}

function ScoreSummary({ match }: { match: Match }) {
  const passed = match.results.filter((r) => r.score === 1).length
  const pct = Math.round((match.final_score ?? 0) * 100)
  return (
    <Card>
      <CardContent className="flex flex-col gap-3">
        <div className="flex items-baseline gap-3">
          <span className="font-heading text-5xl font-semibold tabular-nums">{pct}%</span>
          <span className="text-muted-foreground">
            {passed} of {match.results.length} hidden cases passed
          </span>
        </div>
        <Progress value={pct} />
      </CardContent>
    </Card>
  )
}

function CaseTable({ match }: { match: Match }) {
  return (
    <Card>
      <CardHeader>
        <CardTitle>Per-case breakdown</CardTitle>
      </CardHeader>
      <CardContent>
        <Table>
          <TableHeader>
            <TableRow>
              <TableHead className="w-12">#</TableHead>
              <TableHead className="w-24">Result</TableHead>
              <TableHead>Input</TableHead>
              <TableHead>Expected</TableHead>
              <TableHead>Model output</TableHead>
            </TableRow>
          </TableHeader>
          <TableBody>
            {match.results.map((r) => (
              <TableRow key={r.case_number} className="align-top">
                <TableCell className="tabular-nums">{r.case_number}</TableCell>
                <TableCell>
                  {r.error ? (
                    <Badge variant="destructive">error</Badge>
                  ) : r.score === 1 ? (
                    <Badge>pass</Badge>
                  ) : (
                    <Badge variant="outline">fail</Badge>
                  )}
                  {r.latency_ms !== null && (
                    <div className="mt-1 text-xs text-muted-foreground tabular-nums">{(r.latency_ms / 1000).toFixed(1)}s</div>
                  )}
                </TableCell>
                {/* Untrusted text (inputs, model output) is rendered as plain text, never HTML. */}
                <TableCell>
                  <pre className="max-w-xs whitespace-pre-wrap text-xs">{r.input}</pre>
                </TableCell>
                <TableCell>
                  <pre className="max-w-[14rem] whitespace-pre-wrap text-xs">{r.expected}</pre>
                </TableCell>
                <TableCell>
                  <pre className="max-w-xs whitespace-pre-wrap text-xs">
                    {r.error ? `(${r.error})` : r.output}
                  </pre>
                </TableCell>
              </TableRow>
            ))}
          </TableBody>
        </Table>
      </CardContent>
    </Card>
  )
}
