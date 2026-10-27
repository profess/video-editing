// Countdown math against the server's clock (plans/07). `fetchedAt` is the local time at which `serverTime`
// was received, so local clock error cancels out.
export function remainingMs(deadline: string, serverTime: string, fetchedAt: number, now: number): number {
  const offset = Date.parse(serverTime) - fetchedAt
  return Math.max(0, Date.parse(deadline) - (now + offset))
}

export function formatClock(ms: number): string {
  const total = Math.ceil(ms / 1000)
  return `${Math.floor(total / 60)}:${String(total % 60).padStart(2, '0')}`
}
