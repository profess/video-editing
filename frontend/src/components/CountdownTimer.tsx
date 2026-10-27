import { useEffect, useRef, useState } from 'react'
import { formatClock, remainingMs } from '@/lib/clock'
import { cn } from '@/lib/utils'

type Props = {
  deadline: string
  // Server clock at the moment the match was fetched. Time left = deadline − server time, so a client whose
  // clock is wrong still sees the same countdown as its opponent (plans/07).
  serverTime: string
  onExpire: () => void
}

export function CountdownTimer({ deadline, serverTime, onExpire }: Props) {
  // Captured once per server snapshot: when we learned the server's time.
  const fetchedAt = useRef(Date.now())
  const expired = useRef(false)
  const [now, setNow] = useState(() => Date.now())

  useEffect(() => {
    fetchedAt.current = Date.now()
  }, [serverTime])

  useEffect(() => {
    const id = setInterval(() => setNow(Date.now()), 250)
    return () => clearInterval(id)
  }, [])

  const left = remainingMs(deadline, serverTime, fetchedAt.current, now)
  useEffect(() => {
    if (left === 0 && !expired.current) {
      expired.current = true
      onExpire()
    }
  }, [left, onExpire])

  return (
    <div
      role="timer"
      aria-label="Time left"
      className={cn(
        'font-mono text-2xl font-semibold tabular-nums',
        left <= 30_000 ? 'text-destructive' : 'text-foreground',
      )}
    >
      {formatClock(left)}
    </div>
  )
}
