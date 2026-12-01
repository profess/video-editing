# tests/

## Purpose
The backend test suite, following the testing philosophy in `backend/AGENTS.md`.

## Contents
- `conftest.py`: `database_url` (recreates the test DB with Alembic once per session; skips without `TEST_DATABASE_URL`), table cleanup, and the `harness` fixture (app with a `FakeLLMClient` agent and `llm_agent_vision=False` and `media_min_free_bytes=0` pinned; `TABLES` includes `asset_media`, a vision `FakeLLMClient` that captions every shot "a test shot", a `FakeTranscriber`, httpx client, session factory, temp data dir).
- `unit/`: no DB, no FFmpeg: operations (incl. `test_remove_ranges.py`, `test_make_room.py` with plan 04's canonical cases R1-R16, `test_sync_lock.py` with plan 07-a1's S1-S16, `test_track_operations.py`), document migrations (`test_migrations.py`, M1-M7), domain, footage mapping and log (`test_footage.py`), analyzer parsers, perception tools and image messages (`test_perception.py`), render compiler, agent loop (fake LLM), probe parsing, storage.
- `integration/`: real MySQL: the document v2 Alembic migration (`test_migration_document_v2.py`), and through the API: edit groups, conflicts, undo/redo, history, agent and export jobs, analysis statuses/retry/recovery and the agent reading the index (`test_api_analysis.py`), derived media routes and backfill selection (`test_api_media.py`). `helpers.py` has API helpers (`create_project`, `insert_asset`, `edit`, `op`, `wait_for_job`).
- `media/`: real FFmpeg: probing generated files, upload -> edit -> export end to end with frame-colour checks, upload -> footage index (`test_analysis_end_to_end.py`, fake Whisper and vision model), and proxy/intermediate encodings incl. rotation, VFR, late audio and upload -> served files (`test_media_layers.py`).
- `support/`: the test DSL, domain assertions, and media fixtures.

## How it fits in
`make test` runs everything; media and integration tests skip without FFmpeg / `TEST_DATABASE_URL`, so run them in Docker: `docker compose run --rm backend make test`.

## Gotchas
- pytest-asyncio uses one session-scoped event loop (pyproject) so async fixtures and engines share it.
- No test may touch the network, a real LLM, or a Whisper model download.
