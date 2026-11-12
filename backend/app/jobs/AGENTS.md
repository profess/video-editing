# app/jobs/

## Purpose
Background jobs (plan §7): rows in `jobs`, run in-process with per-kind concurrency limits.

## Contents
- `runner.py`: `create_job`, `get_job`, `list_jobs`, `fail_interrupted_jobs` (startup recovery), `InProcessJobRunner` (semaphore per kind, status transitions, throttled progress), `JobFailed`, `JobContext`, `JobOutcome`.
- `handlers.py`: `run_agent_job` (agent loop, then save with id replay; version conflicts fail the job) and `run_export_job` (resolve files, compile, run FFmpeg, probe output).

## How it fits in
Routes create a `queued` row and schedule `runner.run(job_id)` via FastAPI `BackgroundTasks`. A message queue can later replace `InProcessJobRunner` without changing handlers.

## Gotchas
- Status writes use their own short sessions; never hold a DB session across an LLM call or FFmpeg run.
- Export jobs render the document snapshot stored in `jobs.input`, not the live project.
