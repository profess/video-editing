# app/db/

## Purpose
SQLAlchemy 2.0 (async, asyncmy) models and session factory for MySQL (plan §4.1).

## Contents
- `models.py`: `ProjectRow`, `AssetRow`, `HistoryRow`, `JobRow`; `utcnow()` (naive UTC for `DATETIME(6)`).
- `session.py`: `make_engine()`, `make_session_factory()`, `sync_url()` (asyncmy -> pymysql for Alembic).

## How it fits in
Schema changes need a new migration in `alembic/versions/`, matching these models.

## Gotchas
- MySQL only (JSON columns, `DATETIME(fsp=6)`, ENUMs). Never test against SQLite.
