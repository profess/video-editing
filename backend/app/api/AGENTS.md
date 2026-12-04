# app/api/

## Purpose
HTTP routes (thin: parse, call a service, return) and their schemas (plan §5).

## Contents
- `projects.py`: `/health`, project CRUD, asset upload (also starts the analyze job) / list / get (with per-layer `analysis` status), `/assets/{id}/file` (range requests via `FileResponse`), `GET /assets/{id}/index` (source-time index per layer), `POST /assets/{id}/analyze` (202 + job id); derived media (plan 07-a3): `AssetOut.media` statuses, `GET /assets/{id}/proxy`, `/intermediate/video`, `/intermediate/audio` (range requests; 404 `media_not_ready` / `no_audio` / `no_video` for audio-only assets; the proxy's content type follows its key: `.m4a` → `audio/mp4`), `POST /assets/{id}/media` (rebuild, 202; 409 `media_busy`). `AssetOut.has_video`. `AssetOut.preview_facts` (plans/07-a4-0): the compositor's `AssetFacts` from a ready v2 proxy, else null.
- `capabilities.py` (plans/07-a2 §2.7): `GET /capabilities` → `CapabilitiesOut` (track kinds from the `Track` union's `kind` literals, overlay item kinds from `TextItem.kind`; properties, effects, transitions empty). The compositor's `capabilities.json` must equal it (contract tests both sides).
- `internal.py`: `PUT /internal/exports/{job_id}/output` (hidden from the schema): the renderer uploads the export here; streams into `exports/{job_id}.mp4` (20 GiB cap → 413); 404 `job_not_found`, 409 `not_export` / `not_running`; 204. Unauthenticated like the rest of the POC API.
- `edits.py`: `POST /projects/{id}/operations`, `/undo`, `/redo`, `GET /history`.
- `jobs.py`: `POST /projects/{id}/agent` and `/exports` (create a job row, schedule it with `BackgroundTasks`), `GET /jobs/{id}`, `/projects/{id}/jobs`, `/jobs/{id}/output`.
- `schemas.py`: request/response models; `PreviewFacts` and pure `preview_facts(row, proxy, version)` (size = the intermediate's, `intermediate_size`; rate and frame count = the proxy's; equal to the export's renderer facts); `OperationItem` is a discriminated union on `op` generated from the registry.
- `errors.py`: exception handlers; request-validation errors inside `body.operations[i]` are reported as `operation_invalid` with `op_index`/`rule`.

## How it fits in
Registered in `main.py`. Depends on `services/`, `jobs/runner.py`, and `deps.py`.

## Gotchas
- With `httpx.ASGITransport` (tests), `BackgroundTasks` finish before the response returns, so job tests are deterministic. Media jobs are their own asyncio tasks instead: poll with `wait_for_job`.
- `OperationItem` is typed `Any` for mypy (dynamic union); at runtime it is the real union.
