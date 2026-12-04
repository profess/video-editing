# app/services/

## Purpose
Database-backed workflows. The only code that writes project documents.

## Contents
- `edits.py`: `apply_group()` (load, apply a group in memory, conditional `UPDATE ... WHERE version = ?`, truncate the redo branch, insert one history row), `apply_in_memory()`, `undo()`, `redo()`, `list_history()`, `OperationRequest`, `AppliedOperation`.
- `projects.py`: create/get/list/delete projects, asset lookups, `asset_info()` (incl. `has_video`) and `load_asset_infos()`.
- `assets.py`: `ingest_upload()`: stream to `tmp/`, ffprobe inside the request (video or audio-only files), move to `media/{asset_id}/original.<ext>`, insert the row (`has_video`).
- `analysis.py`: the footage index (plan 03 §4.4-4.5): `start_analysis()` (rows to `pending` + analyze job), `request_analysis()` (re-run given / failed+missing / all layers; 409 `analysis_running`, 422 `nothing_to_analyze`), `analysis_statuses()`, `asset_index()`, `load_indexes()` (rows -> `FootageIndex`, captions merged into shots), `load_layer_data()`, `set_layer()`, `fail_interrupted_analyses()`.
- `media.py` (plan 07-a3): derived media: `start_media()` (rows to `pending` + `media` job), `request_media()` (empty/missing layers = both; 409 `media_busy`), `media_statuses()` (missing row = `pending`), `load_media()` / `ready_media_or_404()` (404 `media_not_ready`), `set_media()` (**upsert**; ignored if the asset is gone), `ready_proxies()` (ready proxy data + version per asset, for `AssetOut.preview_facts`), `layer_outdated()` (pure: ready and older than `VERSIONS[layer]`), `assets_needing_media()` / `queue_missing_media()` (startup backfill: layers with no row, left `pending`/`running`, or ready but outdated).

## How it fits in
Used by `api/` routes and `jobs/handlers.py`. Uses `operations/` for edits and `storage/` for files.

## Gotchas
- Assets without analysis rows (uploaded before the index existed) report every layer `pending`; `request_analysis` with no options re-runs them.
- Media layers are the opposite of index layers on restart: left `pending`/`running` layers are **re-queued** by the startup backfill (they're needed for preview/export), not failed. **A version bump rebuilds** every ready layer of that kind at the next startup (plans/07-a4-0, DECISIONS 025; supersedes A3-c): cheap for proxies, slow for 4K intermediates, so bump `INTERMEDIATE_VERSION` only deliberately. Failed layers are not retried automatically.
- On startup, index layers left `pending` or `running` are failed (their jobs were failed by `fail_interrupted_jobs`), so badges never spin forever.
- Every save is optimistic-concurrency checked; a conflict raises `VersionConflict(current_version)`.
- In `_save`, read `row.id` before `session.rollback()`: touching an expired ORM attribute afterwards triggers a sync reload, which async SQLAlchemy forbids (`MissingGreenlet`).
- Undo restores `document_before` of the head; redo restores `document_after` of the next row (so redo reproduces generated ids exactly).
- `python-multipart` spools the whole upload before `ingest_upload` runs; the 2 GB limit is enforced early from `Content-Length` and again while copying.
