// Single entry point to the backend. The browser only ever talks to /api — never to the LLM provider.

export type TaskSummary = { id: number; title: string; category: string; difficulty: number }
export type SampleCase = { input: string; expected: string }
export type TaskDetail = TaskSummary & { instructions: string; samples: SampleCase[]; hidden_case_count: number }
export type MatchStatus = 'writing' | 'judging' | 'complete' | 'judge_failed'
export type CaseResult = {
  case_number: number
  input: string
  expected: string
  output: string | null
  score: number
  error: string | null
  latency_ms: number | null
}
export type Match = {
  id: number
  status: MatchStatus
  mode: string
  executor_model: string
  task: TaskDetail
  prompt: string | null
  prompt_chars: number | null
  final_score: number | null
  results: CaseResult[]
}
export type Me = { id: number; username: string; rating: number }

export const MAX_PROMPT_CHARS = 2000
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
  createMatch: (taskId: number) => request<{ id: number; status: MatchStatus }>('POST', '/matches', { task_id: taskId }),
  match: (id: number) => request<Match>('GET', `/matches/${id}`),
  submit: (id: number, prompt: string) =>
    request<{ id: number; status: MatchStatus }>('POST', `/matches/${id}/submit`, { prompt }),
}
