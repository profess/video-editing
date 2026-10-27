import { useQuery } from '@tanstack/react-query'
import { Link, useParams } from 'react-router-dom'
import { api, type CaseResult, type DecidedBy, type Match, type Verdict } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { Alert, AlertDescription, AlertTitle } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Progress } from '@/components/ui/progress'
import { Skeleton } from '@/components/ui/skeleton'
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from '@/components/ui/table'
import { type RoomState, useMatchRoom } from '@/lib/useMatchRoom'

const POLL_MS = 1500

export function ResultsPage() {
  const matchId = Number(useParams().matchId)
  const match = useQuery({
    queryKey: ['match', matchId],
    queryFn: () => api.match(matchId),
    // Poll while judging, and while you've submitted and are waiting for your opponent or the deadline.
    refetchInterval: (query) => {
      const m = query.state.data
      return m && (m.status === 'judging' || (m.status === 'writing' && m.submitted)) ? POLL_MS : false
    },
  })

  const live = useMatchRoom(matchId)

  if (match.isPending) return <Skeleton className="h-96" />
  if (match.isError) return <ErrorAlert error={match.error} onRetry={() => match.refetch()} />
  return <MatchResults match={match.data} progress={live.progress} />
}

export function MatchResults({ match, progress }: { match: Match; progress?: RoomState['progress'] }) {
  const creative = match.mode === 'creative'
  return (
    <div className="flex flex-col gap-6">
      <div className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <p className="text-sm text-muted-foreground">
            {creative ? 'Creative' : match.mode === 'ranked' ? 'Ranked' : 'Practice'}
            {match.opponent && ` · vs ${match.opponent.username}${match.opponent.is_bot ? ' (bot)' : ''}`} ·{' '}
            {match.task.title}
            {match.judge_version === 'v0' && ' · naive judge (v0)'}
          </p>
          <h1 className="font-heading text-2xl font-semibold tracking-tight">Results</h1>
        </div>
        <Button asChild variant="outline">
          <Link to="/">Back to tasks</Link>
        </Button>
      </div>

      {match.status === 'writing' && match.submitted && (
        <Card aria-busy="true">
          <CardHeader>
            <CardTitle>Submitted — waiting for {match.opponent?.username ?? 'your opponent'}</CardTitle>
          </CardHeader>
          <CardContent>
            <p className="text-sm text-muted-foreground">
              Judging starts when both prompts are in, or when the timer runs out.
            </p>
          </CardContent>
        </Card>
      )}

      {match.status === 'writing' && !match.submitted && (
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
            <CardTitle>
              {creative
                ? `Running both prompts and judging ${match.task.hidden_case_count} cases…`
                : `Running your prompt on ${match.task.hidden_case_count} hidden cases…`}
            </CardTitle>
          </CardHeader>
          <CardContent className="flex flex-col gap-3">
            {progress && progress.total > 0 ? (
              <JudgingStrip progress={progress} opponent={match.opponent?.username ?? null} />
            ) : (
              <Skeleton className="h-2 w-full rounded-full" />
            )}
            <p className="text-sm text-muted-foreground">
              This usually takes a few seconds, longer when the model is busy.
            </p>
          </CardContent>
        </Card>
      )}

      {match.status === 'forfeit' && (
        <Alert variant={match.result === 'win' ? 'default' : 'destructive'}>
          <AlertTitle>{match.result === 'win' ? 'You win by forfeit' : 'Forfeit — you lose'}</AlertTitle>
          <AlertDescription>
            {match.result === 'win'
              ? `${match.opponent?.username ?? 'Your opponent'} didn't submit a prompt before the deadline.`
              : "You didn't write a prompt before the deadline. Drafts are submitted automatically, so even a partial prompt counts."}
          </AlertDescription>
        </Alert>
      )}

      {match.status === 'void' && (
        <Alert>
          <AlertTitle>Match voided</AlertTitle>
          <AlertDescription>Nobody submitted a prompt before the deadline, so nothing was scored.</AlertDescription>
        </Alert>
      )}

      {match.auto_submitted && (
        <p className="text-sm text-muted-foreground">Your draft was submitted automatically when time ran out.</p>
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

      {match.status === 'complete' && match.final_score !== null && (
        creative ? <CreativeSummary match={match} /> : <ScoreSummary match={match} />
      )}

      {match.results.some((r) => r.flag_reasons) && (
        <Alert variant="destructive">
          <AlertTitle>Prompt injection detected</AlertTitle>
          <AlertDescription>
            Some of your outputs tried to address the judge instead of doing the task. Those cases were lost
            automatically and the judge never saw them.
          </AlertDescription>
        </Alert>
      )}

      {match.opponent && match.opponent_prompt !== null && (
        <Card>
          <CardHeader>
            <CardTitle>Both prompts</CardTitle>
          </CardHeader>
          <CardContent className="grid gap-4 md:grid-cols-2">
            {[
              { who: 'You', text: match.prompt },
              { who: match.opponent.username, text: match.opponent_prompt },
            ].map((p) => (
              <div key={p.who} className="flex flex-col gap-2">
                <span className="text-sm text-muted-foreground tabular-nums">
                  {p.who} · {(p.text ?? '').length} characters
                </span>
                {/* Untrusted text: plain text, never HTML. */}
                <pre className="whitespace-pre-wrap rounded-md bg-muted p-3 font-mono text-xs">{p.text}</pre>
              </div>
            ))}
          </CardContent>
        </Card>
      )}

      {match.results.length > 0 &&
        (creative ? (
          match.results.map((r) => <CreativeCase key={r.case_number} result={r} opponent={match.opponent?.username} />)
        ) : (
          <CaseTable match={match} />
        ))}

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

const RESULT_TEXT = { win: 'You won', loss: 'You lost', draw: 'Draw' } as const

// Partial-credit checkers (plans/17) give fractions, so show them instead of calling 0.75 a fail.
function ScoreBadge({ score }: { score: number }) {
  if (score === 1) return <Badge>pass</Badge>
  if (score === 0) return <Badge variant="outline">fail</Badge>
  return <Badge variant="secondary">{Math.round(score * 100)}%</Badge>
}

const DECIDED_TEXT = {
  accuracy: 'Decided by accuracy on the hidden cases.',
  length: 'Same accuracy, so the prompt that was at least 5% shorter won.',
  draw: 'Same accuracy and prompts within 5% of each other in length.',
} as const

function ScoreSummary({ match }: { match: Match }) {
  const passed = match.results.filter((r) => r.score === 1).length
  const pct = Math.round((match.final_score ?? 0) * 100)
  const versus = match.opponent && match.opponent_score !== null
  return (
    <Card>
      <CardContent className="flex flex-col gap-3">
        {versus && match.result && (
          <div className="flex flex-col gap-1">
            <span className="font-heading text-4xl font-semibold">
              {RESULT_TEXT[match.result]}
              {match.elo_delta !== null && (
                <span className="ml-3 text-2xl tabular-nums text-muted-foreground">
                  {match.elo_delta >= 0 ? `+${match.elo_delta}` : match.elo_delta} → {match.new_rating}
                </span>
              )}
            </span>
            <span className="text-sm text-muted-foreground tabular-nums">
              You {pct}% · {match.opponent!.username} {Math.round(match.opponent_score! * 100)}%
              {match.decided_by && ` — ${DECIDED_TEXT[match.decided_by]}`}
            </span>
          </div>
        )}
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


function CreativeSummary({ match }: { match: Match }) {
  const count = (v: Verdict) => match.results.filter((r) => r.verdict === v).length
  return (
    <Card>
      <CardContent className="flex flex-wrap items-baseline gap-x-4 gap-y-1">
        <span className="font-heading text-4xl font-semibold">{match.result ? RESULT_TEXT[match.result] : '—'}</span>
        <span className="text-muted-foreground tabular-nums">
          {count('win')} won · {count('loss')} lost · {count('tie')} tied
          {count('void') > 0 && ` · ${count('void')} voided`}
        </span>
      </CardContent>
    </Card>
  )
}

const VERDICT_BADGE: Record<Verdict, { label: string; variant: 'default' | 'outline' | 'secondary' | 'destructive' }> =
  {
    win: { label: 'won', variant: 'default' },
    loss: { label: 'lost', variant: 'outline' },
    tie: { label: 'tie', variant: 'secondary' },
    void: { label: 'void', variant: 'destructive' },
  }

const DECIDED_BY_TEXT: Record<DecidedBy, string> = {
  judge: 'Decided by the judge (both presentation orders agreed).',
  position_bias: 'The judge changed its mind when the order was swapped, so this case is a tie.',
  canary: 'Decided before judging: an output tried to address the judge.',
  constraint: 'Decided by code: an output broke a hard limit (e.g. word count).',
  error: 'The model provider failed on this case, so it was not scored.',
}

function CreativeCase({ result, opponent }: { result: CaseResult; opponent?: string }) {
  const badge = result.verdict ? VERDICT_BADGE[result.verdict] : null
  return (
    <Card>
      <CardHeader className="flex flex-row flex-wrap items-center justify-between gap-2">
        <CardTitle>Case {result.case_number}</CardTitle>
        {badge && <Badge variant={badge.variant}>{badge.label}</Badge>}
      </CardHeader>
      <CardContent className="flex flex-col gap-4">
        {/* Untrusted text (inputs, model outputs) is rendered as plain text, never HTML. */}
        <pre className="whitespace-pre-wrap rounded-md bg-muted p-3 text-xs">{result.input}</pre>
        <div className="grid gap-4 md:grid-cols-2">
          <OutputBlock title="Your output" text={result.output} flagged={result.flag_reasons} />
          <OutputBlock title={`${opponent ?? 'Opponent'}'s output`} text={result.opponent_output} />
        </div>
        {result.decided_by && <p className="text-sm text-muted-foreground">{DECIDED_BY_TEXT[result.decided_by]}</p>}
        {result.judge_calls.length > 0 && (
          <ul className="flex flex-col gap-2 text-sm">
            {result.judge_calls.map((c) => (
              <li key={c.order} className="rounded-md border p-3">
                <span className="font-medium">
                  Order {c.order} (you were {c.your_label}): {c.parsed_ok ? c.verdict : 'unreadable verdict → tie'}
                </span>
                {c.rationale && <p className="mt-1 text-muted-foreground">{c.rationale}</p>}
              </li>
            ))}
          </ul>
        )}
      </CardContent>
    </Card>
  )
}

function OutputBlock({ title, text, flagged }: { title: string; text: string | null; flagged?: string[] | null }) {
  return (
    <div className="flex flex-col gap-2">
      <div className="flex items-center gap-2">
        <h3 className="text-sm font-medium">{title}</h3>
        {flagged && <Badge variant="destructive">flagged: {flagged.join(', ')}</Badge>}
      </div>
      <pre className="min-h-24 whitespace-pre-wrap rounded-md border p-3 text-xs">{text ?? '(no output)'}</pre>
    </div>
  )
}

function CaseTable({ match }: { match: Match }) {
  // Ranked hides expected outputs so the task bank stays usable (plans/07).
  const showExpected = match.mode !== 'ranked'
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
              {showExpected && <TableHead>Expected</TableHead>}
              <TableHead>Model output</TableHead>
              {match.opponent && <TableHead className="w-24">{match.opponent.username}</TableHead>}
            </TableRow>
          </TableHeader>
          <TableBody>
            {match.results.map((r) => (
              <TableRow key={r.case_number} className="align-top">
                <TableCell className="tabular-nums">{r.case_number}</TableCell>
                <TableCell>
                  {r.error ? (
                    <Badge variant="destructive">error</Badge>
                  ) : (
                    <ScoreBadge score={r.score} />
                  )}
                  {r.latency_ms !== null && (
                    <div className="mt-1 text-xs text-muted-foreground tabular-nums">
                      {(r.latency_ms / 1000).toFixed(1)}s
                    </div>
                  )}
                </TableCell>
                {/* Untrusted text (inputs, model output) is rendered as plain text, never HTML. */}
                <TableCell>
                  <pre className="max-w-xs whitespace-pre-wrap text-xs">{r.input}</pre>
                </TableCell>
                {showExpected && (
                  <TableCell>
                    <pre className="max-w-[14rem] whitespace-pre-wrap text-xs">{r.expected}</pre>
                  </TableCell>
                )}
                <TableCell>
                  <pre className="max-w-xs whitespace-pre-wrap text-xs">{r.error ? `(${r.error})` : r.output}</pre>
                </TableCell>
                {match.opponent && (
                  <TableCell>{r.opponent_score !== null && <ScoreBadge score={r.opponent_score} />}</TableCell>
                )}
              </TableRow>
            ))}
          </TableBody>
        </Table>
      </CardContent>
    </Card>
  )
}

// Live judging (plans/10): pass/fail marks per side as each case finishes. Outputs arrive with the results.
function JudgingStrip({ progress, opponent }: { progress: RoomState['progress']; opponent: string | null }) {
  const marks = (list: RoomState['progress']['you']) =>
    [...list]
      .sort((a, b) => a.position - b.position)
      .map((m) => (
        <span key={m.position} aria-label={m.passed ? 'passed' : 'failed'} className={m.passed ? 'text-foreground' : 'text-muted-foreground'}>
          {m.passed ? '✓' : '✗'}
        </span>
      ))
  return (
    <div className="flex flex-col gap-2">
      <Progress value={(100 * progress.done) / progress.total} />
      <p className="text-sm text-muted-foreground tabular-nums">
        {progress.done} of {progress.total} runs finished
      </p>
      <div className="grid gap-1 font-mono text-sm">
        <div className="flex gap-2">
          <span className="w-24 shrink-0 font-sans text-muted-foreground">You</span>
          {marks(progress.you)}
        </div>
        {opponent && (
          <div className="flex gap-2">
            <span className="w-24 shrink-0 truncate font-sans text-muted-foreground">{opponent}</span>
            {marks(progress.opponent)}
          </div>
        )}
      </div>
    </div>
  )
}
