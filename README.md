# Prompt Arena

Competitive prompt engineering: write the prompt that gets an AI model to solve a task best, scored automatically against hidden test cases, and (soon) climb a ranked ladder against other players.

> **Status: M2 vertical prototype.** Solo practice matches work end-to-end against a real LLM. Matchmaking, Elo, task generation, and the creative-mode judge are planned — see [`plans/`](plans/00-high-level-plan.md). The course assignment text lives in [`docs/ASSIGNMENT.md`](docs/ASSIGNMENT.md).

## Team Members

- Mark Seeliger (`mseelige`)
- `arthakar`

## Problem

"Prompt engineering" is a skill people claim but rarely measure. Prompt Arena makes it measurable: every player's prompt runs on the same fixed model against the same hidden inputs, and the score comes from code, not opinion.

## Features

Working now (M2):

- Create an account and sign in.
- Pick a practice task and read its instructions and a visible sample case.
- Write a prompt and submit it; it runs on the executor model against every hidden test case.
- See your score and a per-case breakdown (model output, expected output, pass/fail, latency, errors).

Planned: ranked 1v1 queue with ghost/bot opponents, Elo leaderboard, generated tasks with cross-checked answer keys, unranked creative mode with an LLM judge. Details in [`plans/`](plans/).

## Architecture

```text
 Browser (React + TS)
     │  same-origin /api
     ▼
 nginx (frontend container) ──► FastAPI (backend container) ──► PostgreSQL (db container)
                                     │
                                     └──► NRP managed LLM API (executor model, OpenAI-compatible)
```

Request path for a submission:

```text
POST /api/matches/{id}/submit → status=judging → background job:
  for each hidden case: executor(system=player prompt, user=case input)
  → deterministic checker (json_equal) → case_results rows
  → mean score → status=complete (or judge_failed)
UI polls GET /api/matches/{id} until done.
```

The browser never talks to the LLM provider; the API key only exists in the backend container.

## Technology Stack

| Layer | Choice |
| --- | --- |
| Frontend | Vite, React 19, TypeScript, shadcn/ui + Tailwind 4, React Router, TanStack Query |
| Backend | FastAPI, SQLAlchemy 2, Alembic, Pydantic |
| Database | PostgreSQL 16 |
| LLM | NRP managed LLMs (`qwen3-small`, reasoning off) via the `openai` SDK |
| Infra | Docker Compose, nginx, GitLab CI |

## AI Architecture

- **Executor**: a fixed model (`qwen3-small`) with reasoning off, `temperature=0`, fixed seed, 512 max tokens. Settings are snapshotted onto each match so a config change can't affect a match in flight.
- The executor receives exactly two things: the player's prompt (system message) and one case input (user message). It never sees expected outputs or other cases.
- Output is scored **raw** by a deterministic checker. Formatting discipline (e.g. no code fences) is part of the skill.
- Reliability: per-model concurrency limit, retries with backoff on 429/5xx, per-case errors shown to the user, and the match is voided (`judge_failed`) if ≥ 50% of cases fail on the provider side.

## Tools

Planned for the task-generation agent (see [`plans/06`](plans/06-task-generation-pipeline.md)): `get_pool_stats`, `search_similar_tasks`, `run_reference`, `solve_independently`, `test_prompt`, `submit_task`. Not in M2.

## Database

| Table | Purpose |
| --- | --- |
| `users` | accounts, rating |
| `tasks` | task metadata + instructions |
| `task_cases` | sample and hidden cases with expected output + checker |
| `matches` | one play session; status, frozen executor settings |
| `match_players` | a player's prompt and final score in a match |
| `case_results` | executor output, score, error, latency, tokens per case |

Key constraints: `UNIQUE(match_id, user_id, case_id)` on `case_results` makes re-judging idempotent; status columns have `CHECK` constraints. Full planned schema: [`plans/02`](plans/02-database-schema.md).

## Installation

Requires Docker. For the real LLM you need an NRP token from <https://nrp.ai/llmtoken>.

```bash
cp .env.example .env
# edit .env: set NRP_API_KEY (or set LLM_FAKE=1 to run without one)
```

## Running Locally

```bash
docker compose up --build
```

Open <http://localhost:8080>, create an account, and start a practice match. Migrations and the seed task run automatically when the backend starts.

Development without Docker:

```bash
# backend (needs a Postgres; DATABASE_URL in backend/.env)
cd backend && uv venv -p 3.12 .venv && uv pip install -p .venv/bin/python -r requirements-dev.txt
.venv/bin/alembic upgrade head && .venv/bin/python -m app.seed
.venv/bin/uvicorn app.main:app --reload

# frontend (proxies /api to localhost:8000)
cd frontend && npm install && npm run dev
```

## Deployment

Not deployed yet. Plan: UMD VM + Docker Compose + Caddy for HTTPS ([`plans/15`](plans/15-testing-ci-deploy.md)).

## Testing

```bash
cd backend && .venv/bin/pytest            # SQLite; set TEST_DATABASE_URL for Postgres (+ migration tests)
cd frontend && npm test
```

What the tests catch:

| Tests | Failures caught |
| --- | --- |
| `test_checkers.py` | scoring bugs: key order, int vs float, extra keys, fenced/invalid JSON |
| `test_auth.py` | missing auth on any route, bad/expired tokens, user enumeration, input validation |
| `test_matches.py` | hidden cases leaking through the task API, executor receiving expected outputs, other users reading/submitting to your match, double submits, partial failures, voided matches, non-idempotent judging |
| `test_llm.py` | retry policy (retry 429/5xx, not 4xx), empty responses, reasoning-off flag, concurrency bound |
| `test_migrations.py` | migrations that don't upgrade/downgrade cleanly on Postgres |
| Frontend `*.test.tsx` | prompt length/empty validation, results states (judging/voided/errors), XSS in model output, 401 → sign-out |

CI (`.gitlab-ci.yml`) runs lint, tests (with a Postgres service), image builds, and a secret scan. CI never calls the LLM.

## Evaluation

Not yet run. First planned measurement: executor bake-off (lazy vs. strong prompts, 3 repeats) to show the task separates prompt quality — [`plans/14`](plans/14-evaluation.md).

## Security

Implemented in M2: PBKDF2 password hashing, JWT auth on every non-auth route, 404 (not 403) for other users' matches, hidden cases and expected outputs never serialized before judging, prompt length cap, untrusted text rendered as plain text, CSP from nginx, API key only in the backend. Prompt-injection threat model and planned demo: [`plans/13`](plans/13-security-prompt-injection.md).

## Limitations

- One handwritten task; no matchmaking, Elo, or opponents yet.
- **The seed task is not discriminating enough.** In the first real run (2026-10-26, `qwen3-small`), a lazy prompt scored 0/6 — but only because it answered in prose — while both a 211-character "decent" prompt and a 592-character "strong" prompt scored 6/6. Harder hidden cases and the discrimination gate ([`plans/06`](plans/06-task-generation-pipeline.md)) are needed before ranked play means anything.
- Practice results reveal hidden cases (fine for practice; ranked mode won't).
- `temperature=0` is accepted by NRP but determinism hasn't been measured; scores may vary between identical runs.
- Judging runs in-process; a backend restart mid-judging leaves that match in `judging`.
- The executor concurrency limit is per process, so the backend must run a single worker.
- NRP availability: in testing on 2026-10-26, the `gemma` model timed out on every call; the executor model is configurable for this reason.

## Future Work

See [`plans/00-high-level-plan.md`](plans/00-high-level-plan.md) and the numbered low-level plans.
