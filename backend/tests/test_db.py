"""Database behaviour that must hold on MariaDB and SQLite alike (plans/02 D12)."""

from datetime import UTC, datetime, timedelta, timezone

import pytest
from fastapi.testclient import TestClient
from sqlalchemy import select, text
from sqlalchemy.exc import StatementError
from sqlalchemy.orm import Session

from app.models import CaseResult, Match, MatchPlayer, Task, TaskCase, User


def test_aware_datetimes_round_trip_as_utc(db: Session) -> None:
    task = db.scalar(select(Task).limit(1))
    eastern = timezone(timedelta(hours=-5))
    started = datetime(2026, 3, 14, 7, 30, 15, 123456, tzinfo=eastern)
    match = Match(task_id=task.id, executor_model="m", executor_settings={}, started_at=started)
    db.add(match)
    db.commit()
    db.expire_all()

    loaded = db.get(Match, match.id).started_at
    assert loaded.tzinfo is UTC
    assert loaded == started  # same instant, stored as 12:30:15.123456 UTC
    assert loaded.hour == 12


def test_naive_datetimes_are_rejected(db: Session) -> None:
    task = db.scalar(select(Task).limit(1))
    db.add(Match(task_id=task.id, executor_model="m", executor_settings={}, started_at=datetime(2026, 1, 1)))
    with pytest.raises(StatementError, match="naive datetime"):
        db.commit()


def test_default_timestamps_are_aware_utc(db: Session) -> None:
    user = User(username="clock", password_hash="!")
    db.add(user)
    db.commit()
    db.expire_all()
    created = db.get(User, user.id).created_at
    assert created.tzinfo is UTC
    assert abs(datetime.now(UTC) - created) < timedelta(minutes=1)


def test_server_defaults_apply_to_raw_inserts(db: Session) -> None:
    # Columns with server defaults must be filled by the database itself, not only by the ORM.
    db.execute(
        text("INSERT INTO users (username, password_hash, created_at) VALUES ('raw', '!', :now)"),
        {"now": datetime.now(UTC).replace(tzinfo=None)},
    )
    row = db.execute(text("SELECT rating, is_bot FROM users WHERE username = 'raw'")).one()
    assert row.rating == 1200
    assert not row.is_bot


def test_usernames_are_unique_case_insensitively(client: TestClient) -> None:
    assert client.post("/api/auth/register", json={"username": "mark", "password": "password123"}).status_code == 201
    res = client.post("/api/auth/register", json={"username": "Mark", "password": "password123"})
    assert res.status_code == 409


def test_login_is_case_insensitive(client: TestClient) -> None:
    client.post("/api/auth/register", json={"username": "Dana", "password": "password123"})
    res = client.post("/api/auth/login", json={"username": "dana", "password": "password123"})
    assert res.status_code == 200
    assert res.json()["username"] == "Dana"


def test_scores_keep_double_precision(db: Session) -> None:
    # FLOAT (4 bytes) would store 2/3 as 0.666667, breaking accuracy ties and Elo arithmetic.
    task = db.scalar(select(Task).limit(1))
    case = db.scalar(select(TaskCase).where(TaskCase.task_id == task.id).limit(1))
    user = User(username="precise", password_hash="!")
    match = Match(task_id=task.id, executor_model="m", executor_settings={})
    db.add_all([user, match])
    db.flush()
    db.add(MatchPlayer(match_id=match.id, user_id=user.id, final_score=2 / 3))
    db.add(CaseResult(match_id=match.id, user_id=user.id, case_id=case.id, score=1 / 3))
    db.commit()
    db.expire_all()
    assert db.get(MatchPlayer, (match.id, user.id)).final_score == 2 / 3
    assert db.scalar(select(CaseResult.score).where(CaseResult.match_id == match.id)) == 1 / 3
