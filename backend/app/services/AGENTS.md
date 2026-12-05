# app/services/

## Purpose
Database-backed workflows. The only code that writes project documents.

## Contents
- `edits.py`: `apply_group()` (load, apply a group in memory, conditional `UPDATE ... WHERE version = ?`, truncate the redo branch, insert one history row, commit), `apply_group_in()` (plan 09: the same validation, write and history row inside a **caller-owned** transaction on an already locked project row, one recorded id list per operation; `ReplayIdsMismatch` if an operation asks for more ids or leaves some unused; never commits or rolls back), `apply_in_memory()`, `undo()`, `redo()`, `list_history()`, `OperationRequest`, `AppliedOperation`.
- `agent_proposals.py` (plan 09 §4.2, §4.4): `apply_proposal(session, job_id)`: one transaction, job row then project row `SELECT … FOR UPDATE`, checks in order 404 `job_not_found` → 200 already applied (original version) → 409 `proposal_unsupported` → 409 `version_conflict` → 409 `proposal_replay_failed` (rolled back) → write + `applied_version` (a new dict) + commit. `resolve_revision()`: Revise eligibility (422 `revise_not_allowed`) and the stored chain (`root_prompt`, `feedback_history` last 5, `previous_job_id`).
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
- Every save is optimistic-concurrency checked; a conflict raises `VersionConflict(current_version)`. In the caller-owned path (`_save(rollback_on_conflict=False)`) it raises with the locked row's version and does **not** roll back (that would release the caller's row locks).
- `apply_proposal` reads `kind`, `proposal`, `format`, `applied_version` and `base_version` from the raw result dict and validates the proposal only at the replay step, so a corrupt stored proposal is `proposal_replay_failed`, not a 500. Check 2 (already applied) comes before check 4 (version) so a retry after a lost response stays idempotent.
- In `_save`, read `row.id` before `session.rollback()`: touching an expired ORM attribute afterwards triggers a sync reload, which async SQLAlchemy forbids (`MissingGreenlet`).
- Undo restores `document_before` of the head; redo restores `document_after` of the next row (so redo reproduces generated ids exactly).
- `python-multipart` spools the whole upload before `ingest_upload` runs; the 2 GB limit is enforced early from `Content-Length` and again while copying.

check_export_media checks intermediate status for the assets referenced by an export snapshot.
