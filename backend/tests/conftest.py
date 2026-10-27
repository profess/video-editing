"""Test setup. Uses TEST_DATABASE_URL (MariaDB in CI) or falls back to in-memory SQLite.

The LLM is always the FakeLLMClient — tests never call NRP.
"""

import os
from collections.abc import Iterator

import pytest
from fastapi.testclient import TestClient
from sqlalchemy import create_engine
from sqlalchemy.orm import Session, sessionmaker
from sqlalchemy.pool import StaticPool

from app.db import Base, get_db, get_session_factory, make_engine
from app.llm import FakeLLMClient, get_llm
from app.main import app
from app.security.ratelimit import login_throttle
from app.seed import seed

TEST_DATABASE_URL = os.environ.get("TEST_DATABASE_URL")


@pytest.fixture(autouse=True)
def no_background_jobs(monkeypatch: pytest.MonkeyPatch) -> None:
    from app.config import settings

    monkeypatch.setattr(settings, "background_jobs", False)


@pytest.fixture(autouse=True)
def reset_login_throttle() -> Iterator[None]:
    login_throttle.clear()
    yield
    login_throttle.clear()


@pytest.fixture
def session_factory() -> Iterator[sessionmaker]:
    if TEST_DATABASE_URL:
        engine = make_engine(TEST_DATABASE_URL)
    else:
        engine = create_engine("sqlite://", connect_args={"check_same_thread": False}, poolclass=StaticPool)
    Base.metadata.drop_all(engine)
    Base.metadata.create_all(engine)
    factory = sessionmaker(bind=engine, expire_on_commit=False)
    with factory() as db:
        seed(db)
    yield factory
    Base.metadata.drop_all(engine)
    engine.dispose()


@pytest.fixture
def db(session_factory: sessionmaker) -> Iterator[Session]:
    with session_factory() as session:
        yield session


@pytest.fixture
def fake_llm() -> FakeLLMClient:
    return FakeLLMClient()


@pytest.fixture
def client(session_factory: sessionmaker, fake_llm: FakeLLMClient) -> Iterator[TestClient]:
    def _get_db() -> Iterator[Session]:
        with session_factory() as session:
            yield session

    app.dependency_overrides[get_db] = _get_db
    app.dependency_overrides[get_session_factory] = lambda: session_factory
    app.dependency_overrides[get_llm] = lambda: fake_llm
    with TestClient(app) as c:
        yield c
    app.dependency_overrides.clear()


def register(client: TestClient, username: str = "alice", password: str = "password123") -> dict:
    res = client.post("/api/auth/register", json={"username": username, "password": password})
    assert res.status_code == 201, res.text
    return {"Authorization": f"Bearer {res.json()['token']}"}


@pytest.fixture
def auth(client: TestClient) -> dict:
    return register(client)
