# alembic/

## Purpose
Database migrations (Alembic, synchronous PyMySQL against `DATABASE_URL`).

## Contents
- `env.py`: runs migrations; the URL comes from `config.attributes["database_url"]` (tests) or `Settings.database_url`.
- `versions/0001_initial.py`: `projects`, `assets`, `project_history`, `jobs` (plan 01 §4.1).
- `versions/0002_footage_index.py`: `asset_analyses` and the `analyze` job kind (plan 03 §4.2).
- `versions/0003_document_v2.py`: data-only migration rewriting `projects.document`, `project_history.document_before/after` and export jobs' `input.document` to schema v2 (plans/07-a1 §4.3), in batches of 100.
- `versions/0004_asset_media.py`: `asset_media` and the `media` job kind (plan 07-a3 §4.1).
- `versions/0005_asset_has_video.py`: `assets.has_video` (server default true) for audio-only uploads (plans/07-a2 §2.2).
- `script.py.mako`: template for new revisions.

## How it fits in
The container runs `alembic upgrade head` on start; tests run it against a fresh test database.

## Gotchas
- `alembic.ini` sets `prepend_sys_path = .` so `env.py` can import `app`.
- Keep migrations in sync with `app/db/models.py` by hand (no autogenerate step yet).
- Data migrations import only pure functions (`app.domain.migrations`), never models that may change later. Tested by `tests/integration/test_migration_document_v2.py` (downgrade, insert old rows, upgrade, compare).
