"""Migrations round-trip on real Postgres (skipped without TEST_DATABASE_URL)."""

import os

import pytest
from sqlalchemy import create_engine, inspect

from alembic import command
from alembic.config import Config
from app.db import Base

URL = os.environ.get("TEST_DATABASE_URL")
pytestmark = pytest.mark.skipif(not URL, reason="needs Postgres (TEST_DATABASE_URL)")


def test_upgrade_downgrade_upgrade(monkeypatch: pytest.MonkeyPatch) -> None:
    from app import config

    monkeypatch.setattr(config.settings, "database_url", URL)
    engine = create_engine(URL)
    Base.metadata.drop_all(engine)
    with engine.begin() as conn:
        conn.exec_driver_sql("DROP TABLE IF EXISTS alembic_version")

    cfg = Config(os.path.join(os.path.dirname(__file__), "..", "alembic.ini"))
    cfg.set_main_option("script_location", os.path.join(os.path.dirname(__file__), "..", "alembic"))
    command.upgrade(cfg, "head")
    assert set(Base.metadata.tables) <= set(inspect(engine).get_table_names())
    command.downgrade(cfg, "base")
    assert inspect(engine).get_table_names() == ["alembic_version"]
    command.upgrade(cfg, "head")
    command.downgrade(cfg, "base")
    engine.dispose()
