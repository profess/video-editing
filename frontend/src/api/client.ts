// Single entry point to the backend. The browser only ever talks to /api — never to the LLM provider.

export type TaskMode = 'ranked' | 'creative'
export type TaskSummary = { id: number; title: string; category: string; difficulty: number; mode: TaskMode }
export type SampleCase = { input: string; expected: string }
export type RubricItem = { criterion: string; weight: number }
export type TaskDetail = TaskSummary & {
  instructions: string
  samples: SampleCase[]
  hidden_case_count: number
  rubric: RubricItem[] | null
  constraints: { max_words?: number; must_include?: string[] } | null
  // Ranked tasks allow fewer characters than their instructions, so they can't be pasted (plans/00 D13).
  max_prompt_chars: number
}
export type MatchStatus = 'writing' | 'judging' | 'complete' | 'judge_failed' | 'forfeit' | 'void'
export type JudgeVersion = 'v0' | 'v1'
export type Verdict = 'win' | 'loss' | 'tie' | 'void'
export type DecidedBy = 'judge' | 'position_bias' | 'canary' | 'constraint' | 'error'
export type JudgeCall = {
  order: 'AB' | 'BA'
  your_label: 'A' | 'B'
  verdict: 'win' | 'loss' | 'tie'
  parsed_ok: boolean
  rationale: string | null
}
export type CaseResult = {
  case_number: number
  input: string
  expected: string
  output: string | null
  score: number
  error: string | null
  latency_ms: number | null
  opponent_score: number | null
  opponent_output: string | null
  verdict: Verdict | null
  decided_by: DecidedBy | null
  flag_reasons: string[] | null
  judge_calls: JudgeCall[]
}
export type Match = {
  id: number
  status: MatchStatus
  mode: string
  executor_model: string
  judge_version: JudgeVersion | null
  task: TaskDetail
  prompt: string | null
  prompt_chars: number | null
  final_score: number | null
  result: 'win' | 'loss' | 'draw' | null
  opponent_score: number | null
  opponent_prompt: string | null
  // Scored two-player matches: what settled it (plans/05).
  decided_by: 'accuracy' | 'length' | 'draw' | null
  opponent: { username: string; is_bot: boolean; rating: number | null } | null
  elo_delta: number | null
  new_rating: number | null
  results: CaseResult[]
  // Lifecycle (plans/07): count down from deadline − server_time, never the local clock.
  deadline: string | null
  server_time: string
  submitted: boolean
  auto_submitted: boolean
  opponent_submitted: boolean | null
}
export type Me = { id: number; username: string; rating: number; is_admin: boolean }
export type LeaderboardRow = {
  rank: number
  username: string
  rating: number
  games_played: number
  wins: number
  draws: number
  losses: number
}
export type BotLine = { username: string; rating: number; level: string | null }
export type Leaderboard = { players: LeaderboardRow[]; bots: BotLine[]; next_cursor: number | null; min_games: number }
export type RatingPoint = { match_id: number; rating: number; at: string }
export type MatchSummary = {
  id: number
  mode: string
  status: MatchStatus
  task_title: string
  started_at: string
  result: 'win' | 'loss' | 'draw' | null
  final_score: number | null
  elo_delta: number | null
  opponent: string | null
  opponent_is_bot: boolean | null
}
export type Profile = {
  username: string
  rating: number
  games_played: number
  is_bot: boolean
  rank: number | null
  wins: number
  draws: number
  losses: number
  history: RatingPoint[]
}
export type LabelItem =
  | { done: true }
  | {
      done: false
      kind: 'ranked' | 'creative'
      match_id: number
      case_id: number
      a_user_id: number
      b_user_id: number
      task_title: string
      instructions: string
      case_input: string | null
      a: string | null
      b: string | null
    }
export type QueueStatus = {
  queued: boolean
  waited_s: number | null
  window: number | null
  bot_in_s: number | null
  match_id: number | null
}
export type InjectionFlag = {
  id: number
  match_id: number
  username: string
  task_title: string
  case_input: string
  detector: 'regex' | 'classifier'
  reasons: string[]
  output_excerpt: string
  reviewed: boolean
  created_at: string
}

const TOKEN_KEY = 'arena.token'

export class ApiError extends Error {
  status: number
  constructor(status: number, message: string) {
    super(message)
    this.status = status
  }
}

export const tokenStore = {
  get: () => localStorage.getItem(TOKEN_KEY),
  set: (token: string) => localStorage.setItem(TOKEN_KEY, token),
  clear: () => localStorage.removeItem(TOKEN_KEY),
}

let onUnauthorized: () => void = () => {}
export function setUnauthorizedHandler(handler: () => void) {
  onUnauthorized = handler
}

async function request<T>(method: string, path: string, body?: unknown): Promise<T> {
  const headers: Record<string, string> = {}
  const token = tokenStore.get()
  if (token) headers.Authorization = `Bearer ${token}`
  if (body !== undefined) headers['Content-Type'] = 'application/json'

  let res: Response
  try {
    res = await fetch(`/api${path}`, { method, headers, body: body === undefined ? undefined : JSON.stringify(body) })
  } catch {
    throw new ApiError(0, 'Could not reach the server. Check your connection and try again.')
  }

  if (res.status === 401 && token) {
    tokenStore.clear()
    onUnauthorized()
  }
  if (!res.ok) throw new ApiError(res.status, await errorMessage(res))
  if (res.status === 204) return undefined as T
  return (await res.json()) as T
}

async function errorMessage(res: Response): Promise<string> {
  try {
    const data = await res.json()
    if (typeof data.detail === 'string') return data.detail
    // FastAPI validation errors: [{loc, msg}, ...]
    if (Array.isArray(data.detail)) return data.detail.map((d: { msg: string }) => d.msg).join('; ')
  } catch {
    // fall through to the generic message
  }
  return `Request failed (${res.status})`
}

export const api = {
  register: (username: string, password: string) =>
    request<{ token: string; username: string }>('POST', '/auth/register', { username, password }),
  login: (username: string, password: string) =>
    request<{ token: string; username: string }>('POST', '/auth/login', { username, password }),
  me: () => request<Me>('GET', '/auth/me'),
  tasks: () => request<TaskSummary[]>('GET', '/tasks'),
  task: (id: number) => request<TaskDetail>('GET', `/tasks/${id}`),
  createMatch: (taskId: number, judgeVersion?: JudgeVersion) =>
    request<{ id: number; status: MatchStatus }>('POST', '/matches', { task_id: taskId, judge_version: judgeVersion }),
  match: (id: number) => request<Match>('GET', `/matches/${id}`),
  submit: (id: number, prompt: string) =>
    request<{ id: number; status: MatchStatus }>('POST', `/matches/${id}/submit`, { prompt }),
  saveDraft: (id: number, prompt: string) => request<void>('PUT', `/matches/${id}/draft`, { prompt }),
  leaderboard: (cursor = 0) => request<Leaderboard>('GET', `/leaderboard?cursor=${cursor}`),
  profile: (username: string) => request<Profile>('GET', `/users/${encodeURIComponent(username)}`),
  myMatches: (cursor = 0) => request<MatchSummary[]>('GET', `/me/matches?cursor=${cursor}`),
  nextLabel: (kind: 'ranked' | 'creative') => request<LabelItem>('GET', `/admin/labels/next?kind=${kind}`),
  saveLabel: (body: {
    kind: string
    match_id: number
    case_id: number
    a_user_id: number
    b_user_id: number
    winner: 'A' | 'B' | 'tie'
  }) => request<{ ok: boolean }>('POST', '/admin/labels', body),
  joinQueue: () => request<QueueStatus>('POST', '/queue'),
  pollQueue: () => request<QueueStatus>('GET', '/queue'),
  leaveQueue: () => request<void>('DELETE', '/queue'),
  injectionFlags: () => request<InjectionFlag[]>('GET', '/admin/injection-flags'),
  reviewFlag: (id: number) => request<void>('POST', `/admin/injection-flags/${id}/review`),
}
