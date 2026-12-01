# app/jobs/

## Purpose
Background jobs (plan §7): rows in `jobs`, run in-process with per-kind concurrency limits.

## Contents
- `runner.py`: `create_job`, `get_job`, `list_jobs`, `fail_interrupted_jobs` (startup recovery), `InProcessJobRunner` (semaphore per kind, status transitions, throttled progress), `JobFailed`, `JobContext`, `JobOutcome`.
- `handlers.py`: `run_agent_job` (loads the footage index, plus a frame source only when `LLM_AGENT_VISION=true`, runs the agent loop, then saves with id replay; version conflicts fail the job; result includes `looked_at`), `run_export_job` (resolve files, compile, run FFmpeg, probe output), and `run_analyze_job` (plan 03 §4.4: runs the requested index layers in order; a failing layer fails alone; captions are skipped without ready shots; the job fails with `analysis_failed` and per-layer details if any layer failed).

## How it fits in
Routes create a `queued` row and schedule `runner.run(job_id)` via FastAPI `BackgroundTasks`. A message queue can later replace `InProcessJobRunner` without changing handlers.

## Gotchas
- Concurrency per kind: agent 2, export 1, analyze 1 (Whisper is CPU-heavy). Uploads queue an analyze job automatically.
- Layer failure messages are shown to users: `_public_error` strips the file path.
- Status writes use their own short sessions; never hold a DB session across an LLM call or FFmpeg run.
- Export jobs render the document snapshot stored in `jobs.input`, not the live project.
