# app/jobs/

## Purpose
Background jobs (plan §7): rows in `jobs`, run in-process with per-kind concurrency limits.

## Contents
- `runner.py`: `create_job`, `get_job`, `list_jobs`, `fail_interrupted_jobs` (startup recovery), `InProcessJobRunner` (semaphore per kind, status transitions, throttled progress), `JobFailed`, `JobContext`, `JobOutcome`.
- `handlers.py`: runs Normal and Plan agent requests, exports, footage analysis, and media preparation. Export renders the queued snapshot through the compositor service, reports progress, and probes the uploaded output. Start failures and five consecutive failed polls report `renderer_unavailable`.

## How it fits in
Routes create a `queued` row and schedule `runner.run(job_id)` via FastAPI `BackgroundTasks` (media jobs: `deps.start_background`). A message queue can later replace `InProcessJobRunner` without changing handlers.

## Gotchas
- Concurrency per kind: agent 2, export 1, analyze 1 (Whisper is CPU-heavy), media 1 (`MEDIA_CONCURRENCY`). Uploads queue an analyze job and a media job automatically.
- FastAPI `BackgroundTasks` run one after another, so the **media job is started as its own asyncio task** (`deps.start_background`) to run alongside the analyze job; tests wait for it with `wait_for_job`. Startup backfill uses the same helper; shutdown cancels these tasks.
- Layer failure messages are shown to users: `_public_error` strips the file path.
- Status writes use their own short sessions; never hold a DB session across an LLM call or FFmpeg run.
- Export jobs render the document snapshot stored in `jobs.input`, not the live project.
