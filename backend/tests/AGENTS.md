# tests/

## Purpose
The backend test suite, following the testing philosophy in `backend/AGENTS.md`.

## Contents
- `conftest.py`: `database_url` (recreates the test DB with Alembic once per session; skips without `TEST_DATABASE_URL`), table cleanup, and the `harness` fixture (app with a `FakeLLMClient`, httpx client, session factory, temp data dir).
- `unit/`: no DB, no FFmpeg: operations, domain, render compiler, agent loop (fake LLM), probe parsing, storage.
- `integration/`: real MySQL through the API: edit groups, conflicts, undo/redo, history, agent and export jobs. `helpers.py` has API helpers (`create_project`, `insert_asset`, `edit`, `op`).
- `media/`: real FFmpeg: probing generated files and upload -> edit -> export end to end with frame-colour checks.
- `support/`: the test DSL, domain assertions, and media fixtures.

## How it fits in
`make test` runs everything; media and integration tests skip without FFmpeg / `TEST_DATABASE_URL`, so run them in Docker: `docker compose run --rm backend make test`.

## Gotchas
- pytest-asyncio uses one session-scoped event loop (pyproject) so async fixtures and engines share it.
- No test may touch the network or a real LLM.
