import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { useEffect, useRef } from 'react'
import { useNavigate } from 'react-router-dom'
import { ApiError, api } from '@/api/client'
import { ErrorAlert } from '@/components/ErrorAlert'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'

const POLL_MS = 1000

// Joins the ranked queue on arrival and polls until the matchmaker pairs us (plans/08). Polling doubles as the
// heartbeat: entries nobody polls for two minutes are dropped as closed tabs.
export function QueuePage() {
  const navigate = useNavigate()
  const queryClient = useQueryClient()
  const joined = useRef(false)

  const join = useMutation({
    mutationFn: api.joinQueue,
    onSettled: () => queryClient.invalidateQueries({ queryKey: ['queue'] }),
  })
  useEffect(() => {
    if (joined.current) return
    joined.current = true
    join.mutate()
  }, [join])

  const status = useQuery({ queryKey: ['queue'], queryFn: api.pollQueue, refetchInterval: POLL_MS })
  const matchId = status.data?.match_id ?? null
  useEffect(() => {
    if (matchId !== null) navigate(`/play/${matchId}`, { replace: true })
  }, [matchId, navigate])

  const leave = useMutation({ mutationFn: api.leaveQueue, onSuccess: () => navigate('/') })

  // 409 "finish your current ranked match" is fine: the poll returns that match and we go there.
  const joinError = join.isError && !(join.error instanceof ApiError && join.error.status === 409) ? join.error : null
  const s = status.data

  return (
    <div className="mx-auto flex max-w-md flex-col gap-4">
      <Card aria-busy="true">
        <CardHeader>
          <CardTitle className="text-xl">Finding an opponent…</CardTitle>
        </CardHeader>
        <CardContent className="flex flex-col gap-3">
          {s?.queued ? (
            <p className="text-sm text-muted-foreground tabular-nums">
              Searching for {Math.floor(s.waited_s ?? 0)}s · rating window ±{s.window}
              {s.bot_in_s !== null && s.bot_in_s > 0
                ? ` · a bot joins in ${Math.ceil(s.bot_in_s)}s if nobody does`
                : ' · matching you with a bot'}
            </p>
          ) : (
            <p className="text-sm text-muted-foreground">Joining the queue…</p>
          )}
          <Button variant="outline" onClick={() => leave.mutate()} disabled={leave.isPending}>
            Cancel
          </Button>
        </CardContent>
      </Card>
      {joinError && <ErrorAlert error={joinError} />}
      {status.isError && <ErrorAlert error={status.error} onRetry={() => status.refetch()} />}
    </div>
  )
}
