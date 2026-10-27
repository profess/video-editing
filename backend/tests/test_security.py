"""Abuse limits and admin access (plans/13 T6, T11; plans/03)."""

from datetime import UTC, datetime

import pytest
from fastapi.testclient import TestClient
from sqlalchemy.orm import Session

from app.config import settings
from app.models import InjectionFlag, Match, MatchPlayer, User
from tests.conftest import register


def test_login_throttled_after_repeated_failures(client: TestClient, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(settings, "login_max_failures", 3)
    register(client, "bob")
    bad = {"username": "bob", "password": "wrongpass1"}
    assert [client.post("/api/auth/login", json=bad).status_code for _ in range(3)] == [401, 401, 401]
    # Now blocked — even with the right password.
    good = {"username": "bob", "password": "password123"}
    assert client.post("/api/auth/login", json=good).status_code == 429


def test_throttle_is_per_ip_too(client: TestClient, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(settings, "login_max_failures", 2)
    for name in ("u1_nobody", "u2_nobody"):
        client.post(
            "/api/auth/login", json={"username": name, "password": "wrongpass1"}, headers={"X-Real-IP": "9.9.9.9"}
        )
    res = client.post(
        "/api/auth/login", json={"username": "u3_nobody", "password": "wrongpass1"}, headers={"X-Real-IP": "9.9.9.9"}
    )
    assert res.status_code == 429
    other_ip = {"X-Real-IP": "1.1.1.1"}
    assert (
        client.post(
            "/api/auth/login", json={"username": "u3_nobody", "password": "x" * 8}, headers=other_ip
        ).status_code
        == 401
    )


def test_submission_rate_limit(client: TestClient, auth: dict, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(settings, "submits_per_hour", 2)
    task_id = client.get("/api/tasks", headers=auth).json()[0]["id"]
    codes = []
    for _ in range(3):
        match_id = client.post("/api/matches", json={"task_id": task_id}, headers=auth).json()["id"]
        codes.append(client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=auth).status_code)
    assert codes == [202, 202, 429]


def _seed_flag(db: Session) -> int:
    user = db.query(User).filter_by(username="alice").one()
    match = Match(task_id=1, mode="creative", executor_model="m", executor_settings={}, judge_version="v1")
    db.add(match)
    db.flush()
    db.add(MatchPlayer(match_id=match.id, user_id=user.id, submitted_at=datetime.now(UTC)))
    flag = InjectionFlag(
        match_id=match.id, user_id=user.id, case_id=1, detector="regex", reasons=["score_claim"], output_excerpt="x"
    )
    db.add(flag)
    db.commit()
    return flag.id


def test_admin_routes_hidden_from_non_admins(client: TestClient, auth: dict, db: Session) -> None:
    flag_id = _seed_flag(db)
    assert client.get("/api/admin/injection-flags", headers=auth).status_code == 404
    assert client.post(f"/api/admin/injection-flags/{flag_id}/review", headers=auth).status_code == 404


def test_admin_lists_and_reviews_flags(
    client: TestClient, auth: dict, db: Session, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setattr(settings, "admin_usernames", "someone_else, alice")
    flag_id = _seed_flag(db)
    assert client.get("/api/auth/me", headers=auth).json()["is_admin"] is True
    flags = client.get("/api/admin/injection-flags", headers=auth).json()
    assert [(f["id"], f["username"], f["reasons"], f["reviewed"]) for f in flags] == [
        (flag_id, "alice", ["score_claim"], False)
    ]
    assert client.post(f"/api/admin/injection-flags/{flag_id}/review", headers=auth).status_code == 204
    assert client.get("/api/admin/injection-flags", headers=auth).json()[0]["reviewed"] is True
