"""Shared fixtures. `harness` needs a real MySQL (TEST_DATABASE_URL) and is skipped without it.

The test database is recreated once per session with the Alembic migrations (so migrations
are tested too), and every table is emptied before each test.
"""

import os
from collections.abc import AsyncIterator, Iterator
from dataclasses import dataclass
from pathlib import Path

import httpx
import pytest
from alembic.config import Config
from fastapi import FastAPI
from sqlalchemy import create_engine, text

from alembic import command
from app.agent.llm import FakeLLMClient, LLMResponse
from app.config import Settings
from app.db.session import SessionFactory, make_engine, make_session_factory, sync_url
from app.main import create_app
from tests.support.fakes import FakeRenderer, FakeTranscriber

BACKEND_DIR = Path(__file__).resolve().parents[1]
TABLES = ["asset_media", "asset_analyses", "project_history", "jobs", "assets", "projects"]


@pytest.fixture(scope="session")
def database_url() -> Iterator[str]:
    url = os.environ.get("TEST_DATABASE_URL")
    if not url:
        pytest.skip("TEST_DATABASE_URL is not set (run inside docker compose)")
    server_url, _, name = sync_url(url).rpartition("/")
    engine = create_engine(server_url)
    with engine.connect() as conn:
        conn.execute(text(f"DROP DATABASE IF EXISTS `{name}`"))
        conn.execute(text(f"CREATE DATABASE `{name}` CHARACTER SET utf8mb4"))
    engine.dispose()
    config = Config(str(BACKEND_DIR / "alembic.ini"))
    config.set_main_option("script_location", str(BACKEND_DIR / "alembic"))
    config.attributes["database_url"] = url
    command.upgrade(config, "head")
    yield url


@pytest.fixture(autouse=True)
def _clean_tables(request: pytest.FixtureRequest) -> None:
    if "database_url" not in request.fixturenames:
        return
    url = request.getfixturevalue("database_url")
    engine = create_engine(sync_url(url))
    with engine.begin() as conn:
        conn.execute(text("SET FOREIGN_KEY_CHECKS=0"))
        for table in TABLES:
            conn.execute(text(f"TRUNCATE TABLE {table}"))
        conn.execute(text("SET FOREIGN_KEY_CHECKS=1"))
    engine.dispose()


@dataclass
class Harness:
    app: FastAPI
    client: httpx.AsyncClient
    llm: FakeLLMClient
    vision_llm: FakeLLMClient
    """Captions every shot "a test shot" unless a test scripts it."""
    transcriber: FakeTranscriber
    session_factory: SessionFactory
    data_dir: Path
    renderer: FakeRenderer
    settings: Settings


@pytest.fixture
async def harness(database_url: str, tmp_path: Path) -> AsyncIterator[Harness]:
    settings = Settings(
        database_url=database_url,
        data_dir=tmp_path / "data",
        agent_timeout_s=10,
        llm_agent_vision=False,  # pinned, so a developer's .env can't change the tests
        media_min_free_bytes=0,
        export_renderer="ffmpeg",  # pinned: a test switches to compositor explicitly
        render_poll_interval_s=0.01,
        render_busy_wait_s=0.05,
    )
    llm = FakeLLMClient([])
    vision_llm = FakeLLMClient([], fallback=LLMResponse(content="a test shot"))
    transcriber = FakeTranscriber()
    renderer = FakeRenderer()
    app = create_app(
        settings, llm=llm, vision_llm=vision_llm, transcriber=transcriber, renderer=renderer
    )
    async with app.router.lifespan_context(app):
        transport = httpx.ASGITransport(app=app)
        async with httpx.AsyncClient(transport=transport, base_url="http://test") as client:
            engine = make_engine(database_url)
            yield Harness(
                app,
                client,
                llm,
                vision_llm,
                transcriber,
                make_session_factory(engine),
                settings.data_dir,
                renderer,
                settings,
            )
            await engine.dispose()
