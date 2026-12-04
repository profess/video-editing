# app/db/

## Purpose
SQLAlchemy 2.0 (async, asyncmy) models and session factory for MySQL (plan §4.1).

## Contents
- `models.py`: `ProjectRow`, `AssetRow` (`has_video`, false for audio-only uploads; plans/07-a2), `HistoryRow`, `JobRow` (kinds `agent`, `export`, `analyze`, `media`), `AnalysisRow` (`asset_analyses`: one row per asset and index layer with status, analyzer version, JSON data, error; plan 03 §4.2), `MediaRow` (`asset_media`: one row per asset and derived media layer `proxy`/`intermediate`, status, version, JSON data, error; plan 07-a3); `utcnow()` (naive UTC for `DATETIME(6)`).
- `session.py`: `make_engine()`, `make_session_factory()`, `sync_url()` (asyncmy -> pymysql for Alembic).

## How it fits in
Schema changes need a new migration in `alembic/versions/`, matching these models.

## Gotchas
- MySQL only (JSON columns, `DATETIME(fsp=6)`, ENUMs). Never test against SQLite.
