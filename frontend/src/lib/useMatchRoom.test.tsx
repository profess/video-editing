import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { act, render, renderHook, screen } from '@testing-library/react'
import type { ReactNode } from 'react'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { OpponentPanel } from '@/components/OpponentPanel'
import type { ServerEvent } from '@/lib/ws'

// A stand-in for the real socket: tests push server events and inspect what was sent.
const fake = vi.hoisted(() => {
  let listener: ((e: ServerEvent) => void) | null = null
  return {
    sent: [] as object[],
    emit: (e: ServerEvent) => listener?.(e),
    socket: {
      connected: true,
      subscribe: (l: (e: ServerEvent) => void) => {
        listener = l
        return () => (listener = null)
      },
      join: vi.fn(),
      leave: vi.fn(),
      send: (m: object) => fake.sent.push(m),
    },
  }
})
vi.mock('@/lib/ws', () => ({ socket: fake.socket }))

const { useMatchRoom } = await import('@/lib/useMatchRoom')

function wrapper(client: QueryClient) {
  return ({ children }: { children: ReactNode }) => <QueryClientProvider client={client}>{children}</QueryClientProvider>
}

describe('useMatchRoom', () => {
  beforeEach(() => {
    vi.useFakeTimers()
    fake.sent.length = 0
  })
  afterEach(() => vi.useRealTimers())

  it('shows the masked opponent draft and ignores other matches', () => {
    const { result } = renderHook(() => useMatchRoom(7), { wrapper: wrapper(new QueryClient()) })
    expect(fake.socket.join).toHaveBeenCalledWith(7)
    act(() => fake.emit({ type: 'opponent_draft', match_id: 8, view: { masked: '•', chars: 1, lines: 1 }, typing: true }))
    expect(result.current.opponentView).toBeNull()
    act(() => fake.emit({ type: 'opponent_draft', match_id: 7, view: { masked: '•• •', chars: 4, lines: 1 }, typing: true }))
    expect(result.current.opponentView?.masked).toBe('•• •')
    expect(result.current.opponentTyping).toBe(true)
    act(() => vi.advanceTimersByTime(2500))
    expect(result.current.opponentTyping).toBe(false)
  })

  it('debounces drafts to the latest text with increasing revisions', () => {
    const { result } = renderHook(() => useMatchRoom(7), { wrapper: wrapper(new QueryClient()) })
    act(() => {
      result.current.sendDraft('a')
      result.current.sendDraft('ab')
      result.current.sendDraft('abc')
    })
    act(() => vi.advanceTimersByTime(299))
    expect(fake.sent).toEqual([])
    act(() => vi.advanceTimersByTime(1))
    expect(fake.sent).toEqual([{ type: 'draft', match_id: 7, text: 'abc', rev: expect.any(Number) }])
    act(() => {
      result.current.sendDraft('abcd')
      vi.advanceTimersByTime(300)
    })
    const [first, second] = fake.sent as { rev: number }[]
    expect(second.rev).toBeGreaterThan(first.rev)
  })

  it('re-fetches the match when the server reports a change', () => {
    const client = new QueryClient()
    const invalidate = vi.spyOn(client, 'invalidateQueries')
    renderHook(() => useMatchRoom(7), { wrapper: wrapper(client) })
    act(() => fake.emit({ type: 'status', match_id: 7, status: 'judging' }))
    expect(invalidate).toHaveBeenCalledWith({ queryKey: ['match', 7] })
  })

  it('collects judging progress per side', () => {
    const { result } = renderHook(() => useMatchRoom(7), { wrapper: wrapper(new QueryClient()) })
    act(() => {
      fake.emit({ type: 'case_progress', match_id: 7, side: 'you', position: 1, passed: true, done: 1, total: 4 })
      fake.emit({ type: 'case_progress', match_id: 7, side: 'opponent', position: 1, passed: false, done: 2, total: 4 })
    })
    expect(result.current.progress).toEqual({
      you: [{ position: 1, passed: true }],
      opponent: [{ position: 1, passed: false }],
      done: 2,
      total: 4,
    })
  })
})

describe('OpponentPanel', () => {
  const base = { name: 'bob', rating: 1210, isBot: false, typing: false, submitted: false, connected: true }

  it('shows only the masked shape of the prompt', () => {
    render(<OpponentPanel {...base} view={{ masked: '••• ••', chars: 6, lines: 1 }} typing />)
    expect(screen.getByLabelText(/bob's prompt, hidden until the match ends/i)).toHaveTextContent('••• ••')
    expect(screen.getByText('6 characters')).toBeInTheDocument()
    expect(screen.getByText('typing…')).toBeInTheDocument()
  })

  it('says when the live view is paused and when they have submitted', () => {
    const { rerender } = render(<OpponentPanel {...base} view={null} connected={false} />)
    expect(screen.getByText('live view paused')).toBeInTheDocument()
    rerender(<OpponentPanel {...base} view={null} submitted />)
    expect(screen.getByText('submitted')).toBeInTheDocument()
  })
})
