# scripts/

## Purpose
End-to-end demos and the agent evaluation harness.

## Contents
- `client.py`: small sync API client (`Api`), `op()`, lavfi demo clip generator, `describe()` (ffprobe), `timeline()`.
- `demo_manual.py`: sub-goal A against a running API: upload three clips, every v1 operation, undo/redo, export.
- `demo_agent.py`: sub-goal B against a running API with the real model: agent edit, then export.
- `eval_agent.py`: the 10-case agent evaluation (N runs each, in memory, real model); writes `plans/results/agent-eval-<date>-<model>.md`.

## How it fits in
`make demo-manual` / `make demo-agent` inside the backend container (`API_URL`, `DEMO_DIR` env vars); `make eval-agent MODEL=... RUNS=...` (runs on the host with uv, needs `NRP_API_KEY`).

## Gotchas
- `eval_agent.py` imports the test DSL from `tests/support`; run it from `backend/`.
- The evaluation costs real model calls; never run it in CI.
