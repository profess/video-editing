# 07 — Match Lifecycle

Parent: [00](00-high-level-plan.md) · Uses: [05 scoring](05-executor-and-scoring.md), [09 Elo](09-elo.md) · Fed by: [08 matchmaking](08-matchmaking-ghosts-bots.md)

> **Status 2026-10-27: implemented** (`app/lifecycle.py`, migration `0002`).
> - **What's built:**
>   - The state machine with conditional transitions, including `forfeit` and `void`.
>   - Server-side deadlines with a 3s grace period.
>   - `PUT /draft` autosave, with the draft restored on reload.
>   - A sweeper running every 2s that auto-submits drafts (`auto_submitted`), then judges, forfeits, or voids.
>   - Recovery for matches stuck in `judging` for more than 120s that aren't running in this process.
>   - A countdown driven by server time that submits the editor at 0:00.
> - **Verified:** 17 tests on SQLite and MariaDB, plus a live run: a draft auto-submitted at the deadline was judged, and a match with no draft was voided.
> - **Deviations:**
>   - Drafts autosave over REST every 10s, because the WebSocket draft stream arrives with `10`.
>   - Submit re-checks for "everyone submitted" in a fresh transaction after committing. Two players submitting at the same moment could otherwise each miss the other's submission and leave the match sitting in WRITING until the deadline.
>   - Judging now picks players by `submitted_at`, not `prompt_text`, because drafts live in `prompt_text`.
>   - The job queue is in-process `asyncio` tasks with no "N matches ahead of you" position; a queue position needs a shared backlog (`10`).
> - **Not yet:**
>   - Timed matches are only created by matchmaking (`08`). Practice stays untimed.
>   - The ranked reveal policy (no expected outputs), because there are no ranked matches before `08`.

## State machine

```text
              create (08)
                  │
                  ▼
   ┌──────── WRITING ────────┐
   │  both submitted         │ deadline passed
   │  (or ghost/bot + you)   │
   ▼                         ▼
JUDGING              one submitted → FORFEIT (submitter wins)
   │                 none submitted → VOID (no rating change)
   ├── success ──► COMPLETE  (ratings updated, 09)
   └── ≥50% case errors ──► JUDGE_FAILED (no rating change)
```

All transitions happen in **one place** (`match_service.transition(match, to)`), which checks the allowed-transition table and does `UPDATE matches SET status=:to WHERE id=:id AND status=:from`. Zero rows updated → someone else already transitioned → no-op. This is the guard against double-judging and double rating updates.

## Timing

| Setting | Value | Notes |
| --- | --- | --- |
| Writing time | 5:00 ranked, unlimited practice | `deadline = started_at + 5min`, set server-side |
| Grace period | 3s after deadline | Network latency allowance; server rejects after `deadline + grace` |
| Auto-submit | On deadline, the client submits its current draft; server also stores drafts (below) | So closing the tab at 4:59 isn't an instant forfeit |
| Draft autosave | Streamed over the WebSocket (`draft`, debounced 300ms) and flushed to `match_players.prompt_text` at most every 3s (`10`). Fallback when the socket is down: `PUT /api/matches/{id}/draft` every 10s | Stored with `submitted_at` NULL; the same draft feeds the opponent's masked live view (`16` §5) |
| Clock | Countdown driven by `deadline − server_time` from WS snapshots/status events | Clients with skewed clocks see the same time remaining |

At deadline, the **deadline sweeper** (background loop, every 2s) finds `WRITING` matches past `deadline + grace`:
- Any player with a draft but no submit → their draft is auto-submitted.
- Player with no draft at all → treated as not submitted.
Then it transitions per the diagram.

## Opponent types in the lifecycle

| Opponent | When their prompt exists | Notes |
| --- | --- | --- |
| Human | When they submit | Both must submit or hit deadline |
| Ghost | At match creation (copied from source match) | Match goes to JUDGING as soon as **you** submit |
| Bot | Stored per (task, bot) in `bot_prompts`; "typed" out over time and submitted at `finish_at` (`16` §6) | Match goes to JUDGING when both you and the bot have submitted, or at deadline |
| None (practice) | — | JUDGING on submit; no rating change |

## Judging execution

- Triggered by the transition into `JUDGING`; enqueued as a job (`asyncio` task queue in-process for POC).
- Each finished case calls `on_case(side, position, passed)` → WS `case_progress` to both players (`10`).
- Job queue is **bounded and ordered**: FIFO by submit time. With executor concurrency of 6, and 12 calls/match, roughly 1 match judges at a time; the UI shows queue position ("2 matches ahead of you").
- On backend restart, any match stuck in `JUDGING` for > 2 min is re-enqueued (judging is idempotent per `05`).

## Hidden-case reveal (resolves `OPEN` from `01`)

- **Practice**: full reveal (inputs + expected) after submit.
- **Ranked**: show per-case pass/fail, your output, and the case *input*, but **not expected outputs**, so tasks survive for future ghost matches. Expected outputs are revealed once a task is retired.

`OPEN`: is that reveal policy fun enough? Players learn a lot from seeing expected outputs.

## Endpoints

| Method | Path | Notes |
| --- | --- | --- |
| POST | `/api/matches` | Practice: `{task_id}`. Ranked matches are created only by matchmaking |
| GET | `/api/matches/{id}` | State for the current user (fields depend on status, see `03` rules) |
| PUT | `/api/matches/{id}/draft` | Autosave fallback when the WS is down, only while WRITING |
| POST | `/api/matches/{id}/test` | Run the current draft on the **sample case only**; max 3 per player per match; returns output + pass/fail (`16` step 5, optional) |
| POST | `/api/matches/{id}/submit` | 202; 409 if already submitted or not WRITING; 422 too long |
| GET | `/api/me/matches?cursor=` | History, paginated |

## Tests

- Every allowed transition succeeds; every disallowed one is rejected.
- Concurrent submit from both players → exactly one JUDGING transition, one judge job.
- Deadline: draft auto-submitted; no draft → forfeit; neither → void.
- Restart recovery re-enqueues stuck matches without duplicate results.
- Ranked results never include `expected`.
- `GET /api/matches/{id}` never includes the opponent's `prompt_text` while WRITING or JUDGING.
- Bot match: bot auto-submits at `finish_at`; you submitting first → stays WRITING until the bot submits (or deadline).
