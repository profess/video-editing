# 01 — M2 Vertical Slice (due Thu Oct 29, 2026)

Parent: [00-high-level-plan.md](../00-high-level-plan.md) · Depends on: [04-llm-provider-nrp.md](../04-llm-provider-nrp.md)

## Goal

One real request travels the whole path:

```text
React UI → FastAPI → PostgreSQL → NRP LLM (executor) → checker → PostgreSQL → React UI
```

A logged-in user opens a task, writes a prompt, submits it, and sees a per-case pass/fail breakdown that was computed from real LLM calls and read back from the database.

## In scope

| Area | M2 version |
| --- | --- |
| Auth | Register + login (username/password), JWT bearer token, `GET /api/auth/me` |
| Tasks | **One** hand-written task seeded into the DB: 1 visible sample case + 6 hidden cases |
| Match | **Solo practice match only**: user clicks "Start", a `matches` row is created with them as the only player |
| Execution | Submit → run prompt on each hidden case through the executor (`qwen3-small`, reasoning off, per `04`) → deterministic checker → store `case_results` |
| Scoring | Mean case score = `final_score`. Prompt length stored (tiebreak later) |
| UI | 4 views: Login/Register, Task list, Task + prompt editor, Results |
| Infra | `docker compose up` runs `frontend` (nginx serving built Vite app, proxying `/api`), `backend`, `db`. Alembic migration on startup + idempotent seed |
| Repo | `.gitignore`, `.env.example`, README "Running Locally" section, basic GitLab CI (lint + backend tests) |

## Explicitly out of scope (do not build for M2)

Matchmaking/queue, Elo, opponents (ghost/bot/human), timers, WebSockets, task generation, LLM judge, creative mode, leaderboard, deployment.

## The seed task

**"Invoice → JSON"** (category `extraction`, checker `json_equal`)

Player sees:
> Given the text of an invoice or receipt, output **only** a JSON object `{"date": "YYYY-MM-DD", "total": <number>}` where `total` is the final amount due in the document's currency, as a number with no currency symbol.

Hidden cases deliberately include edge cases (plan D3):
1. Clean US format (`Date: 03/14/2026 … Total: $42.10`)
2. European date and decimal comma (`14.03.2026 … Gesamt: 1.234,50 €`)
3. Subtotal + tax + total present — must pick total, not subtotal
4. Total with a discount line after it ("Amount due" differs from "Total")
5. Date written out (`March 3rd, 2026`)
6. Noise: two dates (order date vs. invoice date), must pick invoice date

Each case's expected output is written by hand and double-checked by the other teammate (this is the M2 stand-in for the D4 cross-check).

## Database (M2 subset of `02-database-schema.md`)

```text
users(id PK, username UNIQUE, password_hash, rating DEFAULT 1200, created_at)
tasks(id PK, title, category, instructions, difficulty, status, created_at)
task_cases(id PK, task_id FK→tasks ON DELETE CASCADE, input, expected, checker, is_hidden)
matches(id PK, task_id FK→tasks, status, mode, executor_model, started_at, completed_at)
match_players(match_id FK, user_id FK, prompt_text, prompt_chars, submitted_at, final_score, PK(match_id,user_id))
case_results(id PK, match_id FK, user_id FK, case_id FK, executor_output, score, error, latency_ms, input_tokens, output_tokens)
```

`matches.executor_model` is stored from day one so scores stay interpretable if the model changes.

## API contract (agree on this first — lets frontend and backend work in parallel)

| Method | Path | Auth | Request | Response |
| --- | --- | --- | --- | --- |
| POST | `/api/auth/register` | — | `{username, password}` | `201 {token, username}` · `409` taken · `422` invalid |
| POST | `/api/auth/login` | — | `{username, password}` | `200 {token, username}` · `401` |
| GET | `/api/auth/me` | ✓ | — | `{id, username, rating}` |
| GET | `/api/tasks` | ✓ | — | `[{id, title, category, difficulty}]` |
| GET | `/api/tasks/{id}` | ✓ | — | `{id, title, instructions, samples: [{input, expected}], hidden_case_count}` — **never** hidden cases |
| POST | `/api/matches` | ✓ | `{task_id}` | `201 {id, status: "writing"}` |
| POST | `/api/matches/{id}/submit` | ✓ (must be a player) | `{prompt}` (1–2000 chars) | `202 {id, status: "judging"}` |
| GET | `/api/matches/{id}` | ✓ (must be a player) | — | `{id, status, task, prompt, final_score, results: [{case_number, output, score, error, latency_ms}]}` |

Validation rules:
- Submitting twice → `409`. Submitting to someone else's match → `404` (don't leak existence).
- Prompt > 2000 chars → `422`.

Judging runs as a FastAPI `BackgroundTask` after the `202`; the UI polls `GET /api/matches/{id}` every 1.5s until `status ∈ {complete, judge_failed}`. (Simple now; becomes a worker queue in `07`.)

Status transitions: `writing → judging → complete`, or `judging → judge_failed` if **every** case errored (e.g. NRP down). Partial errors score 0 for that case and show the error in the UI.

**Hidden-case reveal**: for practice mode M2, results show the hidden inputs/expected so the user can learn. `OPEN` for ranked: revealing them burns the task for ghost matches — decide in `07`.

## Frontend views

| View | Route | Contents | States to handle |
| --- | --- | --- | --- |
| Auth | `/login` | shadcn `Card` + `Form`, tabs for login/register | invalid creds, username taken, validation errors |
| Tasks | `/` | Task list (shadcn `Table` or cards), "Practice" button | empty list, load error |
| Play | `/tasks/:id/play` | Instructions, sample case, `Textarea` with live char counter (/2000), Submit | submitting spinner, 422/409 errors |
| Results | `/matches/:id` | Score header, per-case table (pass/fail badge, output, latency), your prompt | **judging** (progress/skeleton), judge_failed (retry message), partial errors |

Token stored in `localStorage`; TanStack Query handles fetching + polling; a single `api.ts` attaches the bearer token and redirects to `/login` on 401.

## Backend modules

```text
backend/app/
  main.py          # app, CORS (dev only), routers
  config.py        # pydantic-settings, reads .env
  db.py, models.py # SQLAlchemy 2 models
  auth.py          # pbkdf2 hashing, JWT, current_user dependency
  llm.py           # NRP client wrapper (spec in 04)
  checkers.py      # exact / normalized / json_equal
  judging.py       # run_match(match_id): executor over cases → checkers → persist
  routers/{auth,tasks,matches}.py
  seed.py          # idempotent insert of the invoice task
alembic/versions/0001_initial.py
tests/
```

## Tests required for M2

- `checkers`: each checker on match / mismatch / malformed JSON / whitespace.
- API: register → login → me; duplicate username 409; unauthenticated 401; can't read another user's match (404); submit twice 409; prompt too long 422.
- `judging`: with a **fake LLM client** (from `04`) returning canned outputs → correct per-case scores and final score; all-errors → `judge_failed`.
- Frontend: one Vitest test that the Play page disables Submit when the prompt is empty / over the limit.

## Demo script (what we show at M2)

1. `docker compose up` from a clean clone.
2. Register, open "Invoice → JSON", click Practice.
3. Submit a **lazy prompt** ("Extract the date and total.") → low score, show failing edge cases.
4. Submit a **strong prompt** → higher score.
5. Show the rows in `case_results` via `psql` to prove the DB path.

Step 3 vs 4 is also the first evidence that the game is discriminating (risk #1).

## Schedule

No ownership split for the proof of concept — order of work:

| Day | Work |
| --- | --- |
| Mon Oct 26 | Executor bake-off (`04`) · FastAPI scaffold, models, Alembic migration, auth |
| Tue Oct 27 | NRP wrapper, checkers, seed task, judging, backend tests · Vite + shadcn scaffold, routing, `api.ts` |
| Wed Oct 28 | Auth / Tasks / Play / Results views with polling · Dockerfiles + nginx + compose · CI job, `.env.example` |
| Thu Oct 29 | End-to-end run from clean clone, fix, demo rehearsal |

## Acceptance criteria

Status 2026-10-26: built and verified locally (see README). CI not yet run on GitLab (nothing pushed).

- [x] Fresh clone + `cp .env.example .env` + set `NRP_API_KEY` + `docker compose up` → app at `http://localhost:8080`.
- [x] A new user can register, submit a prompt, and see results within ~30s. (Measured 1.6–3.1s.)
- [x] Results come from real NRP calls (latency + token counts visible in DB).
- [x] Lazy vs. strong prompt produce visibly different scores. (0/6 vs 6/6 — but a mid-quality prompt also scored 6/6; task needs harder cases.)
- [x] Hidden cases never appear in any response before submission (checked by an API test).
- [ ] Backend tests pass in GitLab CI. (Pass locally on SQLite and Postgres.)
- [x] No secrets in the repo.

## Risks for this milestone

| Risk | Mitigation |
| --- | --- |
| NRP token not issued in time (needs namespace with LLM flag) | Request **today**. Fallback: fake client behind the same interface so the demo still runs end-to-end; say so honestly at M2 |
| NRP latency / 429s during demo | Concurrency limit + retries (`04`); pre-record a backup run |
| Scope creep | Anything not in "In scope" waits for M3 |
