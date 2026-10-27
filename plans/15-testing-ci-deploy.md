# 15 — Testing, CI/CD & Deployment

Parent: [00](00-high-level-plan.md) · Course requirements §6.8, §6.11–6.13

## Test layers

| Layer | Tool | Covers | Where defined |
| --- | --- | --- | --- |
| Backend unit | pytest | checkers, Elo math, aggregation, JSON extraction, retry policy | `05`, `09`, `04` |
| Backend API | pytest + httpx `AsyncClient` | every endpoint's happy path + auth + error codes | `01`, `03`, `07`, `08` |
| Database | pytest against **real MariaDB** (CI service container) | migrations up/down, constraints, concurrency (`FOR UPDATE SKIP LOCKED`, rating idempotency) | `02`, `08`, `09` |
| AI behavior | pytest with `FakeLLMClient` (CI) + eval harness on real NRP (manual) | judging logic, gate, cross-check, injection suite | `05`, `06`, `12`, `13`, `14` |
| Frontend | Vitest + Testing Library | components and page states | `11` |
| End-to-end | Playwright (post-M3) | register → practice → results on compose stack w/ fake LLM | `11` |

"What failures do our tests catch?" (README requirement) is answered by a table mapping each test file to the failure it guards against — maintained alongside the tests.

**CI never calls NRP.** `LLM_FAKE=1` swaps in `FakeLLMClient`.

## GitLab CI (`.gitlab-ci.yml`)

```text
stages: lint → test → build → security

lint:      ruff check + ruff format --check (backend) · eslint + tsc --noEmit (frontend)
test:      backend pytest (services: mariadb:11.8) · frontend vitest · openapi types diff check
build:     docker build backend, frontend, sandbox
security:  gitleaks · pip-audit · npm audit --audit-level=high · bandit
```

Runs on every push and MR; MRs can't merge red. (Course requires MR review per major feature — keep that even without an ownership split.)

## Docker Compose

```text
services:
  db        mariadb:11.8 image (`MARIADB_AUTO_UPGRADE=1`), named volume, healthcheck `healthcheck.sh --connect --innodb_initialized`
  backend   FastAPI (1 uvicorn worker — see 04/10), runs `alembic upgrade head && python -m app.seed` on start
  frontend  nginx serving Vite build; proxies /api and /api/ws to backend; sets CSP
  sandbox   no network, read-only, limited (06) — internal network only
networks: public (frontend↔backend), internal (backend↔db, backend↔sandbox)
```

`docker compose up` from a clean clone + `.env` is the grading path — tested by a CI job that brings the stack up and curls `/api/health`.

`.env.example`:

```text
MARIADB_USER=arena
MARIADB_PASSWORD=arena
MARIADB_DATABASE=arena
MARIADB_ROOT_PASSWORD=change-me
DATABASE_URL=mysql+pymysql://arena:arena@db:3306/arena?charset=utf8mb4
JWT_SECRET=change-me
ENV=development
NRP_BASE_URL=https://ellm.nrp-nautilus.io/v1
NRP_API_KEY=
LLM_EXECUTOR_MODEL=qwen3-small
LLM_GENERATOR_MODEL=qwen3
LLM_JUDGE_MODEL=gpt-oss
LLM_EMBED_MODEL=qwen3-embedding
LLM_EXECUTOR_CONCURRENCY=6
LLM_FAKE=0
```

## Deployment (decide by M3)

| Option | Pros | Cons |
| --- | --- | --- |
| **UMD VM** + compose | Same compose file as local; free; sandbox container works as-is | Manual setup, need HTTPS (Caddy) |
| Fly.io | Easy HTTPS, Docker-native | Free tier tight; sandbox `network_mode: none` needs a different approach |
| Render | Simple | Separate services, no compose; sandbox harder |

**Recommend UMD VM + compose + Caddy for HTTPS**, since the sandbox and single-process assumptions fit it directly. Deploy job (optional): on `main`, SSH to VM, `git pull && docker compose up -d --build`. Provide a test account for graders and seed bots so a grader alone still gets matches (`08`).

## Observability (lightweight)

- Structured JSON logs (request id, user id, match id).
- `/api/health` (DB + NRP reachability), `/api/admin/stats` (queue length, judging backlog, NRP error rate from `llm_calls`).
