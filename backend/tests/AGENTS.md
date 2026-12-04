# tests/

## Purpose
The backend test suite, following the testing philosophy in `backend/AGENTS.md`.

## Contents
- `conftest.py`: `database_url` (recreates the test DB with Alembic once per session; skips without `TEST_DATABASE_URL`), table cleanup, and the `harness` fixture (app with a `FakeLLMClient` agent and `llm_agent_vision=False`, `media_min_free_bytes=0`, `export_renderer="ffmpeg"` and fast render polling pinned; a `FakeRenderer` (`harness.renderer`); `TABLES` includes `asset_media`, a vision `FakeLLMClient` that captions every shot "a test shot", a `FakeTranscriber`, httpx client, session factory, temp data dir).
- `unit/`: no DB, no FFmpeg: operations (incl. `test_remove_ranges.py`, `test_make_room.py` with plan 04's canonical cases R1-R16, `test_sync_lock.py` with plan 07-a1's S1-S16 and A2's audio rows S17-S22, `test_audio_tracks.py`, `test_track_operations.py`), document migrations (`test_migrations.py`, M1-M7), domain, footage mapping and log (`test_footage.py`), analyzer parsers, perception tools and image messages (`test_perception.py`), render compiler and `render_payload` table, `test_proxy_v2.py` (`layer_outdated` and `preview_facts` tables, plans/07-a4-0), `test_capabilities.py` (committed `compositor/src/capabilities.json` == `GET /capabilities`; path from `CAPABILITIES_JSON`, fails if the file is missing), agent loop (fake LLM), probe parsing (incl. audio-only), storage.
- `integration/`: real MySQL: the document v2 Alembic migration (`test_migration_document_v2.py`), and through the API: edit groups, conflicts, undo/redo, history, agent and export jobs, analysis statuses/retry/recovery and the agent reading the index (`test_api_analysis.py`), derived media routes, backfill selection incl. outdated proxies, and `preview_facts` (`test_api_media.py`), compositor exports with a fake renderer client, the internal upload route and `/capabilities` (`test_api_export_compositor.py`). `helpers.py` has API helpers (`create_project`, `insert_asset`, `edit`, `op`, `wait_for_job`).
- `media/`: real FFmpeg: probing generated files, upload -> edit -> export end to end with frame-colour checks, upload -> footage index (`test_analysis_end_to_end.py`, fake Whisper and vision model), and proxy/intermediate encodings incl. rotation, VFR, late audio, proxy/intermediate alignment at 30, 29.97, variable and 240 fps (A4.0 P1), preview facts == export facts (P2) and upload -> served files (`test_media_layers.py`).
- `render_service/test_parity.py` (marker `renderer`): plans/07-a2 §4.4 parity (acceptance R1) against the **running renderer service**: the app is served by a real uvicorn server in the test loop (the renderer fetches intermediates from it and uploads to it), five cases (the end-to-end edit sequence, text past the end at 120 fps, two video tracks, an audio track, text with a background); cases 1, 2 and 5 are also exported with FFmpeg and compared (equal frame counts, mean colour within 16 per channel). Skipped unless `RENDERER_URL` (default `http://renderer:8300`) answers `/health`.
- `support/`: the test DSL, domain assertions, and media fixtures.

## How it fits in
`make test` runs everything; media and integration tests skip without FFmpeg / `TEST_DATABASE_URL`, so run them in Docker: `docker compose run --rm backend make test`. Parity: `docker compose up -d renderer && docker compose run --rm backend pytest -m renderer`.

## Gotchas
- pytest-asyncio uses one session-scoped event loop (pyproject) so async fixtures and engines share it.
- No test may touch the network, a real LLM, or a Whisper model download. The one exception is the local renderer service in the parity test (same compose network, skipped when absent).
