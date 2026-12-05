# 09 Agent plan mode: implementation test results (2026-12-05)

Spec: [../09-agent-plan-mode.md](../completed/09-agent-plan-mode.md). All runs use fake LLM clients; no network.

## Backend (Docker, MySQL test DB)

Command: `docker run --rm --network <compose>_default -v "$PWD/backend:/app" -v "$PWD/compositor/src:/compositor-src:ro" -e CAPABILITIES_JSON=/compositor-src/capabilities.json -e TEST_DATABASE_URL=mysql+asyncmy://root:root@mysql:3306/editor_test_p9 <backend image> sh -c 'make lint typecheck; pytest -q'`

| Check | Result |
|---|---|
| ruff (lint + format) | clean |
| mypy | clean (78 files) |
| pytest (unit + integration + media) | **535 passed**, 0 failed (baseline before plan 09: 438 in unit + integration) |

New tests: `tests/unit/test_agent_plan_mode.py` (mode rules, proposal results, size cap, `build_revise_prompt`), `tests/integration/test_api_agent_proposals.py` (45 tests: generation, Apply check order, idempotency, concurrency, races, Revise).

## Frontend

Command: `npm run check` in `frontend/` (tsc, oxlint, prettier, vitest).

| Check | Result |
|---|---|
| tsc, oxlint, prettier | clean |
| vitest | **236 passed** in 17 files (baseline 180) |

New tests: `features/editor/model/agentResult.test.ts`, `diffDocuments.test.ts`, `features/editor/viewOnly.test.tsx`, rewritten `features/agent/AgentPanel.test.tsx` (31 tests).

## Not run (need the real model, network, or the full stack)

- `scripts/eval_agent.py` and `scripts/eval_footage.py` (incl. new case F7, propose + revise "keep the pause before 'okay so'"). The system prompt gained `{mode_rules}`, so **both evals must be re-run** before the spec moves to `plans/completed/`.
- Playwright `e2e/editor.spec.ts` (needs the running stack), including the new `E2E_AGENT=1` plan-mode test.
- `npm run build` was not run separately (tsc runs in `npm run check`).
