import { act, render, screen } from '@testing-library/react'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { formatClock, remainingMs } from '@/lib/clock'
import { CountdownTimer } from './CountdownTimer'

describe('clock math', () => {
  it('counts down from the server clock, not the local one', () => {
    const deadline = '2026-10-27T12:05:00Z'
    const serverTime = '2026-10-27T12:00:00Z'
    // Local clock is 10 minutes fast; the answer must still be 5:00 left.
    const fetchedAt = Date.parse('2026-10-27T12:10:00Z')
    expect(remainingMs(deadline, serverTime, fetchedAt, fetchedAt)).toBe(300_000)
    expect(remainingMs(deadline, serverTime, fetchedAt, fetchedAt + 299_000)).toBe(1_000)
    expect(remainingMs(deadline, serverTime, fetchedAt, fetchedAt + 400_000)).toBe(0)
  })

  it('formats minutes and seconds', () => {
    expect(formatClock(300_000)).toBe('5:00')
    expect(formatClock(61_500)).toBe('1:02')
    expect(formatClock(0)).toBe('0:00')
  })
})

describe('CountdownTimer', () => {
  beforeEach(() => {
    vi.useFakeTimers()
    vi.setSystemTime(new Date('2026-10-27T12:00:00Z'))
  })
  afterEach(() => vi.useRealTimers())

  it('fires onExpire exactly once when time runs out', () => {
    const onExpire = vi.fn()
    render(<CountdownTimer deadline="2026-10-27T12:00:02Z" serverTime="2026-10-27T12:00:00Z" onExpire={onExpire} />)
    expect(screen.getByRole('timer')).toHaveTextContent('0:02')
    act(() => vi.advanceTimersByTime(2_500))
    expect(screen.getByRole('timer')).toHaveTextContent('0:00')
    act(() => vi.advanceTimersByTime(5_000))
    expect(onExpire).toHaveBeenCalledOnce()
  })
})
