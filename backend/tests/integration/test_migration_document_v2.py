"""Alembic 0003 rewrites every stored document to schema v2 and back (plans/07-a1 §4.3)."""

import json
from pathlib import Path
from typing import Any

from alembic.config import Config
from sqlalchemy import create_engine, text

from alembic import command
from app.db.session import sync_url
from app.domain.document import ProjectDocument

BACKEND_DIR = Path(__file__).resolve().parents[2]
NOW = "2026-11-16 00:00:00"
STYLE = {"font_size": 64, "color": "#FFFFFF", "position": "bottom", "background": False}


def v1_doc(clip_ms: int) -> dict[str, Any]:
    clip = {
        "id": "c1",
        "asset_id": "a1",
        "timeline_start_ms": 0,
        "source_in_ms": 0,
        "source_out_ms": clip_ms,
    }
    text_item = {
        "id": "t1",
        "text": "Hi",
        "timeline_start_ms": 0,
        "duration_ms": 1000,
        "style": STYLE,
    }
    return {
        "schema_version": 1,
        "settings": {"width": 1920, "height": 1080, "fps": 60},
        "tracks": [
            {"id": "tv", "kind": "video", "clips": [clip]},
            {"id": "tt", "kind": "text", "items": [text_item]},
        ],
    }


def _config(url: str) -> Config:
    config = Config(str(BACKEND_DIR / "alembic.ini"))
    config.set_main_option("script_location", str(BACKEND_DIR / "alembic"))
    config.attributes["database_url"] = url
    return config


def _stored(url: str) -> dict[str, Any]:
    engine = create_engine(sync_url(url))
    with engine.connect() as conn:
        project = conn.execute(text("SELECT document FROM projects")).scalar_one()
        before, after = conn.execute(
            text("SELECT document_before, document_after FROM project_history")
        ).one()
        jobs = dict(conn.execute(text("SELECT kind, input FROM jobs")).all())
    engine.dispose()
    load = lambda value: json.loads(value) if isinstance(value, str) else value  # noqa: E731
    return {
        "project": load(project),
        "before": load(before),
        "after": load(after),
        "export": load(jobs["export"]),
        "agent": load(jobs["agent"]),
    }


def test_document_v2_migration_upgrades_and_downgrades_every_stored_document(
    database_url: str,
) -> None:
    config = _config(database_url)
    command.downgrade(config, "0002")
    try:
        engine = create_engine(sync_url(database_url))
        with engine.begin() as conn:
            conn.execute(
                text("INSERT INTO projects VALUES ('p1', 'P', :doc, 2, 1, :now, :now)"),
                {"doc": json.dumps(v1_doc(3000)), "now": NOW},
            )
            conn.execute(
                text(
                    "INSERT INTO project_history (project_id, seq, actor, agent_job_id, "
                    "operations, document_before, document_after, created_at) "
                    "VALUES ('p1', 1, 'user', NULL, '[]', :b, :a, :now)"
                ),
                {"b": json.dumps(v1_doc(2000)), "a": json.dumps(v1_doc(3000)), "now": NOW},
            )
            for job_id, kind, job_input in [
                ("j1", "export", {"version": 2, "document": v1_doc(3000)}),
                ("j2", "agent", {"base_version": 1, "prompt": "cut it"}),
            ]:
                conn.execute(
                    text(
                        "INSERT INTO jobs (id, project_id, kind, status, input, created_at) "
                        "VALUES (:id, 'p1', :kind, 'succeeded', :input, :now)"
                    ),
                    {"id": job_id, "kind": kind, "input": json.dumps(job_input), "now": NOW},
                )
        engine.dispose()
        original = _stored(database_url)

        command.upgrade(config, "head")
        upgraded = _stored(database_url)
        for key in ("project", "before", "after"):
            assert ProjectDocument.model_validate(upgraded[key]).schema_version == 2
        assert ProjectDocument.model_validate(upgraded["export"]["document"]).tracks[1].kind == (
            "overlay"
        )
        assert upgraded["agent"] == original["agent"]

        command.downgrade(config, "0002")
        assert _stored(database_url) == original
    finally:
        command.upgrade(config, "head")
