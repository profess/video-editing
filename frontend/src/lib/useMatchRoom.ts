import { useQueryClient } from '@tanstack/react-query'
import { useCallback, useEffect, useRef, useState } from 'react'
import { type DraftView, type ServerEvent, socket } from '@/lib/ws'

export type CaseMark = { position: number; passed: boolean }
export type RoomState = {
  connected: boolean
  opponentView: DraftView | null
  opponentTyping: boolean
  opponentSubmitted: boolean
  progress: { you: CaseMark[]; opponent: CaseMark[]; done: number; total: number }
}

const EMPTY: RoomState = {
  connected: false,
  opponentView: null,
  opponentTyping: false,
  opponentSubmitted: false,
  progress: { you: [], opponent: [], done: 0, total: 0 },
}

// Live view of one match (plans/10): the opponent's masked draft, submit state, and judging progress. Any
// status change re-fetches the match over REST, which stays the source of truth.
export function useMatchRoom(matchId: number) {
  const queryClient = useQueryClient()
  const [state, setState] = useState<RoomState>({ ...EMPTY, connected: socket.connected })
  const typingTimer = useRef<ReturnType<typeof setTimeout> | null>(null)
  const rev = useRef(0)
  const pending = useRef<ReturnType<typeof setTimeout> | null>(null)

  useEffect(() => {
    const refetch = () => {
      queryClient.invalidateQueries({ queryKey: ['match', matchId] })
      queryClient.invalidateQueries({ queryKey: ['me'] })
    }
    const onEvent = (e: ServerEvent) => {
      if (!('match_id' in e) || e.match_id !== matchId) return
      switch (e.type) {
        case 'match_snapshot':
          setState((s) => ({
            ...s,
            opponentView: e.opponent.view,
            opponentSubmitted: Boolean(e.opponent.submitted),
          }))
          break
        case 'opponent_draft':
          setState((s) => ({ ...s, opponentView: e.view, opponentTyping: true }))
          if (typingTimer.current) clearTimeout(typingTimer.current)
          typingTimer.current = setTimeout(() => setState((s) => ({ ...s, opponentTyping: false })), 2000)
          break
        case 'opponent_submitted':
          setState((s) => ({ ...s, opponentSubmitted: true, opponentTyping: false }))
          refetch()
          break
        case 'case_progress':
          setState((s) => ({
            ...s,
            progress: {
              you: e.side === 'you' ? [...s.progress.you, { position: e.position, passed: e.passed }] : s.progress.you,
              opponent:
                e.side === 'opponent'
                  ? [...s.progress.opponent, { position: e.position, passed: e.passed }]
                  : s.progress.opponent,
              done: e.done,
              total: e.total,
            },
          }))
          break
        case 'status':
        case 'match_complete':
          refetch()
          break
      }
    }
    const unsubscribe = socket.subscribe(onEvent, (connected) => setState((s) => ({ ...s, connected })))
    socket.join(matchId)
    return () => {
      socket.leave(matchId)
      unsubscribe()
      if (typingTimer.current) clearTimeout(typingTimer.current)
      if (pending.current) clearTimeout(pending.current)
    }
  }, [matchId, queryClient])

  // Debounced to 300ms; the server rate-limits to 10/s and ignores stale revisions.
  const sendDraft = useCallback(
    (text: string) => {
      if (pending.current) clearTimeout(pending.current)
      pending.current = setTimeout(() => {
        // Time-based so a reloaded page never sends a revision the server already saw (and would ignore).
        rev.current = Math.max(rev.current + 1, Date.now())
        socket.send({ type: 'draft', match_id: matchId, text, rev: rev.current })
      }, 300)
    },
    [matchId],
  )

  return { ...state, sendDraft }
}
