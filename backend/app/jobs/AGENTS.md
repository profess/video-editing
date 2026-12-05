# app/jobs/

## Purpose
Background jobs (plan §7): rows in `jobs`, run in-process with per-kind concurrency limits.

## Contents
- `runner.py`: `create_job`, `get_job`, `list_jobs`, `fail_interrupted_jobs` (startup recovery), `InProcessJobRunner` (semaphore per kind, status transitions, throttled progress), `JobFailed`, `JobContext`, `JobOutcome`.
- `handlers.py`: `run_agent_job` (loads the footage index, plus a frame source only when `LLM_AGENT_VISION=true`, runs the agent loop; **Normal** (`mode` `apply` or missing): checks the version at start, saves with id replay, version conflicts fail the job, result `AppliedAgentResult`; **Plan** (`propose`, plan 09): loads the latest saved version (no start check), saves nothing, result `ProposalAgentResult` via `proposal_result()` (`proposal: null` without edits; `proposal_too_large` above 1 MiB); a Revise job's prompt comes from `build_revise_prompt` with the previous job's reply and operations, loaded at run time; results include `looked_at`), `run_export_job` (FFmpeg path: resolve files, compile, run FFmpeg, probe output; with `EXPORT_RENDERER=compositor`: `too_long_for_compositor`, fail fast with `media_not_ready` / `media_failed` unless every used intermediate is ready (DECISIONS 016), build the payload, start the render (retry `busy` for `RENDER_BUSY_WAIT_S`, then `renderer_busy`; `renderer_unavailable`), poll and forward progress (`render_failed` with the renderer's code, `render_lost`, `render_timeout` after `300 + 4·duration_s` s with a cancel), probe the uploaded `exports/{job}.mp4`; cancels the render if the job is cancelled or crashes), `run_media_job` (plan 07-a3: proxy then intermediate; a failing layer fails alone; missing file → `asset_missing`; any failure → `media_failed` with per-layer details; data-dir paths stripped from errors), and `run_analyze_job` (plan 03 §4.4: runs the requested index layers in order; a failing layer fails alone; captions are skipped without ready shots; shots and captions are `skipped` ("no video") for audio-only assets; the job fails with `analysis_failed` and per-layer details if any layer failed).

## How it fits in
Routes create a `queued` row and schedule `runner.run(job_id)` via FastAPI `BackgroundTasks` (media jobs: `deps.start_background`). A message queue can later replace `InProcessJobRunner` without changing handlers.

## Gotchas
- Concurrency per kind: agent 2, export 1, analyze 1 (Whisper is CPU-heavy), media 1 (`MEDIA_CONCURRENCY`). Uploads queue an analyze job and a media job automatically.
- FastAPI `BackgroundTasks` run one after another, so the **media job is started as its own asyncio task** (`deps.start_background`) to run alongside the analyze job; tests wait for it with `wait_for_job`. Startup backfill uses the same helper; shutdown cancels these tasks.
- Layer failure messages are shown to users: `_public_error` strips the file path.
- Status writes use their own short sessions; never hold a DB session across an LLM call or FFmpeg run.
- Export jobs render the document snapshot stored in `jobs.input`, not the live project.
