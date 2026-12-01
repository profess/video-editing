# app/

## Purpose
The FastAPI backend: project documents, edit operations, the editing agent, media probing, rendering, and background jobs.

## Contents
- `main.py`: `create_app()` factory and lifespan (DB engine, storage, agent and vision LLM clients, Whisper transcriber, job runner, startup job and analysis recovery, derived media backfill; cancels background tasks on shutdown). `app` is the uvicorn entry point.
- `config.py`: `Settings` from environment / `.env` (plan §10).
- `deps.py`: `AppDeps` (shared dependencies on `app.state.deps`, incl. `vision_llm`, `transcriber`, and `start_background()` / `cancel_background()` for tasks started outside a request) and FastAPI dependency helpers.
- `errors.py`: `AppError` hierarchy with stable codes, rendered as `{"error": {code, message, details}}`.
- `domain/`: the project document model, invariants, readable notation.
- `operations/`: the registry and every edit operation (pure functions).
- `services/`: database-backed workflows: saving edit groups, undo/redo, projects, asset upload.
- `api/`: HTTP routes and request/response schemas (thin).
- `agent/`: LLM client, tool generation, prompt, agent loop, footage log, perception tools (`get_transcript`, `find_in_transcript`, `get_silences`, `find_fillers`, and `view_frames` only with `LLM_AGENT_VISION`).
- `jobs/`: background job runner and the agent/export/analyze job handlers.
- `render/`: document -> FFmpeg compiler and FFmpeg runner.
- `media/`: ffprobe parsing, frame grabs, the footage index analyzers (silences, Whisper transcript, shots, captions), and the proxy/intermediate transcodes.
- `storage/`: storage interface and local-disk implementation.
- `db/`: SQLAlchemy models and session factory.

## How it fits in
Dependency direction: `api` -> `services`/`jobs` -> `operations`/`agent`/`render` -> `domain`. `operations`, `render`, and `domain` never touch the DB, files, or network.

## Gotchas
- `create_app()` builds dependencies in the lifespan, so `app.state.deps` exists only while the app is running (tests use `app.router.lifespan_context`).
- Job handlers receive dependencies through a lazy reference because the runner is built before `AppDeps`.
