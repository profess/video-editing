// One WebSocket per tab (plans/10): auth as the first message, ping every 20s, reconnect with backoff 1s → 30s.
// Events only say *that* something changed; callers re-fetch over REST. Every screen also works without it.
import { tokenStore } from '@/api/client'

export type ServerEvent =
  | { type: 'ready' }
  | { type: 'pong' }
  | { type: 'error'; code: string }
  | { type: 'match_found'; match_id: number }
  | {
      type: 'match_snapshot'
      match_id: number
      status: string
      server_time: string
      deadline: string | null
      you: { submitted: boolean }
      opponent: { view: DraftView | null; submitted: boolean | null }
    }
  | { type: 'opponent_draft'; match_id: number; view: DraftView; typing: boolean }
  | { type: 'opponent_submitted'; match_id: number }
  | { type: 'status'; match_id: number; status: string }
  | {
      type: 'case_progress'
      match_id: number
      side: 'you' | 'opponent'
      position: number
      passed: boolean
      done: number
      total: number
    }
  | { type: 'match_complete'; match_id: number; result: string; elo_delta: number; new_rating: number }
export type DraftView = { masked: string; chars: number; lines: number }

type Listener = (event: ServerEvent) => void
type StatusListener = (connected: boolean) => void

class Socket {
  private ws: WebSocket | null = null
  private listeners = new Set<Listener>()
  private statusListeners = new Set<StatusListener>()
  private rooms = new Set<number>()
  private backoff = 1000
  private ping: ReturnType<typeof setInterval> | null = null
  private retry: ReturnType<typeof setTimeout> | null = null
  connected = false

  private url() {
    const proto = window.location.protocol === 'https:' ? 'wss' : 'ws'
    return `${proto}://${window.location.host}/api/ws`
  }

  private ensure() {
    if (this.ws || typeof WebSocket === 'undefined' || !tokenStore.get()) return
    const ws = new WebSocket(this.url())
    this.ws = ws
    ws.onopen = () => ws.send(JSON.stringify({ type: 'auth', token: tokenStore.get() }))
    ws.onmessage = (e) => {
      const event = JSON.parse(e.data) as ServerEvent
      if (event.type === 'ready') {
        this.setConnected(true)
        this.backoff = 1000
        this.rooms.forEach((id) => this.send({ type: 'join_match', match_id: id }))
        this.ping = setInterval(() => this.send({ type: 'ping' }), 20_000)
      }
      this.listeners.forEach((l) => l(event))
    }
    ws.onclose = (e) => {
      this.ws = null
      this.setConnected(false)
      if (this.ping) clearInterval(this.ping)
      // 4401 = bad token: don't hammer the server; the REST 401 handler signs the user out.
      if (e.code !== 4401 && this.listeners.size > 0) {
        this.retry = setTimeout(() => this.ensure(), this.backoff)
        this.backoff = Math.min(this.backoff * 2, 30_000)
      }
    }
  }

  private setConnected(value: boolean) {
    this.connected = value
    this.statusListeners.forEach((l) => l(value))
  }

  send(message: object) {
    if (this.ws?.readyState === WebSocket.OPEN) this.ws.send(JSON.stringify(message))
  }

  subscribe(listener: Listener, onStatus?: StatusListener) {
    this.listeners.add(listener)
    if (onStatus) this.statusListeners.add(onStatus)
    this.ensure()
    return () => {
      this.listeners.delete(listener)
      if (onStatus) this.statusListeners.delete(onStatus)
      if (this.listeners.size === 0) this.close()
    }
  }

  join(matchId: number) {
    this.rooms.add(matchId)
    this.send({ type: 'join_match', match_id: matchId })
  }

  leave(matchId: number) {
    this.rooms.delete(matchId)
  }

  close() {
    if (this.retry) clearTimeout(this.retry)
    this.ws?.close()
    this.ws = null
  }
}

export const socket = new Socket()
