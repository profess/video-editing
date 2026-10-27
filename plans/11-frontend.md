# 11 — Frontend

Parent: [00](00-high-level-plan.md) decision D7 · API: [01](completed/01-m2-vertical-slice.md), [07](07-match-lifecycle.md), [08](08-matchmaking-ghosts-bots.md), [09](09-elo.md) · Live: [10](10-realtime.md)

> **Status 2026-10-27: implemented.**
> - **Pages:** a three-column arena (your prompt · the task · the opponent's live masked prompt) with a server-time countdown, a queue screen, the leaderboard (with bot reference lines), a profile with a rating chart, history, results with both scores, the reason, the Elo change, both prompts after the match, and live judging marks, plus forfeit, void and waiting states.
> - **Verified:** 37 Vitest tests, and a live browser run of a full human-vs-human match.
> - **Deviations:**
>   - Below `lg` the arena stacks vertically instead of using tabs.
>   - `api/types.ts` is still hand-written, not generated from OpenAPI.
>   - No shared `<QueryState>` wrapper; each page handles its loading, error and empty states inline.
> - **Not yet:** the Playwright end-to-end suite in CI (`15`).

## Stack

Vite + React + TypeScript (strict), shadcn/ui + Tailwind, React Router, TanStack Query, `react-hook-form` + `zod` (shadcn's form pattern). The API is always reached through `/api` (Vite dev proxy locally, nginx in Docker) — the frontend never talks to NRP.

## Structure

```text
frontend/src/
  api/          client.ts (fetch wrapper, bearer token, 401 → /login), types.ts, hooks per resource
  components/ui/ shadcn generated components (owned code)
  components/   PromptEditor, CaseResultTable, CountdownTimer, RatingBadge, QueueStatus,
                OpponentPanel (masked live view), TaskPanel, JudgingStrip
  pages/        Login, Home, Queue, Play (arena), Results, Leaderboard, Profile, History, Admin
  lib/          auth context, ws.ts (socket client: auth, reconnect/backoff, typed events),
                useMatchRoom(matchId) hook → {snapshot, opponentView, progress, connected}
```

`api/types.ts` is generated from FastAPI's OpenAPI schema (`openapi-typescript`) so frontend types can't drift from the backend. Regenerated in CI; diff → fail.

## Views

| Route | Page | Key UI | States |
| --- | --- | --- | --- |
| `/login` | Login / Register | Tabs, form validation | invalid creds, taken username, throttled (429) |
| `/` | Home | **Play Ranked** button, **Practice** task list, your rating, recent matches | queued (timer, window, cancel), match found → navigate |
| `/queue` (or Home overlay) | Queue | "Searching… 4s · ±100 · bot in 4s", Cancel | match found → `/play/:id` |
| `/play/:matchId` | **Arena — three columns** (`16` §5): **left** your prompt editor (char counter /2000, save status, Test on sample, Submit); **middle** task title, instructions, sample case, **countdown**; **right** opponent box (name, rating, human/bot badge, **live masked draft**, char count, typing indicator, submitted state). Bottom strip: live judging progress per side. Below `lg`: tabs You / Task / Opponent | submitting, you-submitted-waiting, opponent-submitted, deadline auto-submit, judging (per-case ✓/✗ streaming), live view paused (socket down → polling), network error retry |
| `/matches/:id` | Results | Winner banner, both scores, Elo Δ, per-case table side by side (pass/fail, outputs), both prompts (after complete), tiebreak explanation | judging (queue position + progress bar), judge_failed / void explanation, partial case errors |
| `/leaderboard` | Leaderboard | Ranked table, paginated | empty, loading |
| `/u/:username` | Profile | Rating chart over time, W/D/L, match list | not found |
| `/admin` | Admin (is_admin only) | Generation runs + reject reasons, injection flags | — |

Practice uses the same Play/Results pages with no timer and no opponent.

## UX rules (§6.1: loading, error, partial-result states)

- Every query has explicit loading (shadcn `Skeleton`), error (message + retry), and empty states — enforced by a shared `<QueryState>` wrapper.
- Judging is slow (several seconds to minutes when queued) → always show *what* is happening ("Running case 4/6", "2 matches ahead of you").
- Toasts (`sonner`) for transient errors; inline messages for form errors.
- Prompt editor: monospace, `Ctrl/Cmd+Enter` to submit, warns before leaving the page with an unsubmitted draft.

## Security on the client

- Never render user/LLM text as HTML. Executor outputs and opponent prompts are shown in `<pre>` with React escaping; no `dangerouslySetInnerHTML`, no markdown renderer for untrusted text.
- nginx sends a CSP: `default-src 'self'; connect-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'`.

## Tests (Vitest + Testing Library)

- PromptEditor: counter, disabled at 0 / > 2000 chars, Cmd+Enter submits.
- Results: renders judging, complete, judge_failed states from fixtures.
- CountdownTimer: triggers auto-submit at 0 (fake timers); uses server time offset, not the local clock.
- Arena: renders three columns from a fixture snapshot; `opponent_draft` event updates the right column; `opponent_submitted` locks it; socket close shows "live view paused" and starts polling.
- `useMatchRoom`: debounces drafts to 300ms, re-joins and re-snapshots after reconnect (mocked socket).
- API client: 401 redirects to login.
- An XSS fixture (`<img src=x onerror=…>` as executor output) renders as text.

Playwright end-to-end (post-M3): register → practice match → results, against the compose stack with `FakeLLMClient` enabled via env flag.
