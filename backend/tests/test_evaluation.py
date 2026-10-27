"""Evaluation (plans/14): blind labeling and the metrics computed from stored data."""

from datetime import timedelta

import pytest
from fastapi.testclient import TestClient
from sqlalchemy import select
from sqlalchemy.orm import Session

from app import evaluation
from app.config import settings
from app.db import utcnow
from app.llm import FakeLLMClient
from app.models import CaseResult, GenerationRun, LLMCall, Match, MatchPlayer, Task, TaskCase, User
from tests.conftest import register
from tests.test_lifecycle import _duel


@pytest.fixture
def admins(client: TestClient, monkeypatch: pytest.MonkeyPatch) -> tuple[dict, dict]:
    monkeypatch.setattr(settings, "admin_usernames", "ann,ben")
    return register(client, "ann"), register(client, "ben")


def _played(client: TestClient, db: Session, fake: FakeLLMClient) -> int:
    """A completed two-player ranked-style match where alice (longer prompt loses the tiebreak) vs bob."""
    fake.default = "wrong"
    alice, bob = register(client, "alice"), register(client, "bob")
    match_id = _duel(db, "alice", "bob")
    db.get(Match, match_id).mode = "ranked"
    db.commit()
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "a" * 200}, headers=alice)
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "b" * 100}, headers=bob)
    return match_id


def _uid(db: Session, name: str) -> int:
    return db.scalar(select(User.id).where(User.username == name))


def test_labeling_is_blind_and_each_item_once(client: TestClient, db: Session, fake_llm, admins) -> None:
    ann, _ = admins
    match_id = _played(client, db, fake_llm)
    item = client.get("/api/admin/labels/next?kind=ranked", headers=ann).json()
    assert item["match_id"] == match_id and {item["a"], item["b"]} == {"a" * 200, "b" * 100}
    assert not {"result", "decided_by", "username", "final_score"} & set(item)  # no hint of the verdict
    body = {k: item[k] for k in ("kind", "match_id", "case_id", "a_user_id", "b_user_id")} | {"winner": "A"}
    assert client.post("/api/admin/labels", json=body, headers=ann).status_code == 201
    assert client.post("/api/admin/labels", json=body, headers=ann).status_code == 409
    assert client.get("/api/admin/labels/next?kind=ranked", headers=ann).json() == {"done": True}


def test_label_must_name_the_match_players(client: TestClient, db: Session, fake_llm, admins) -> None:
    ann, _ = admins
    match_id = _played(client, db, fake_llm)
    body = {"kind": "ranked", "match_id": match_id, "a_user_id": 999, "b_user_id": _uid(db, "bob"), "winner": "A"}
    assert client.post("/api/admin/labels", json=body, headers=ann).status_code == 422


def test_labeling_is_admin_only(client: TestClient, auth: dict) -> None:
    assert client.get("/api/admin/labels/next", headers=auth).status_code == 404


def test_agreement_with_the_system_and_between_humans(client: TestClient, db: Session, fake_llm, admins) -> None:
    ann, ben = admins
    match_id = _played(client, db, fake_llm)  # bob wins on length
    alice, bob = _uid(db, "alice"), _uid(db, "bob")
    # ann sees alice as A and picks bob (B); ben sees bob as A and also picks bob (A): same judgment.
    for headers, a, b, winner in ((ann, alice, bob, "B"), (ben, bob, alice, "A")):
        body = {"kind": "ranked", "match_id": match_id, "a_user_id": a, "b_user_id": b, "winner": winner}
        client.post("/api/admin/labels", json=body, headers=headers)
    assert evaluation.label_agreement(db, "ranked") == {
        "labels": 2,
        "labelers": 2,
        "system_agreement": 1.0,
        "human_agreement": 1.0,
        "human_pairs": 1,
    }


def test_position_bias_rate(db: Session, client: TestClient) -> None:
    register(client, "alice")
    task = db.scalar(select(Task).where(Task.mode == "creative"))
    cases = list(db.scalars(select(TaskCase).where(TaskCase.task_id == task.id, TaskCase.is_hidden)))
    match = Match(task_id=task.id, mode="creative", status="complete", executor_model="m", executor_settings={})
    db.add(match)
    db.flush()
    user = _uid(db, "alice")
    for case, decided in zip(cases, ("judge", "position_bias", "canary"), strict=False):
        db.add(CaseResult(match_id=match.id, user_id=user, case_id=case.id, score=0.5, decided_by=decided))
    db.commit()
    assert evaluation.position_bias(db) == {"judged_cases": 2, "position_bias": 1, "rate": 0.5}  # canary excluded


def test_generation_summary(db: Session) -> None:
    db.add_all(
        [
            GenerationRun(model="qwen3", prompt_version="v1", outcome="accepted", tool_calls=6,
                          details={"cross_check": {"kept": 12, "inputs": 14}}),
            GenerationRun(model="qwen3", prompt_version="v1", outcome="rejected", reason="tiers", tool_calls=8,
                          details={"cross_check": {"kept": 11, "inputs": 14}}),
            GenerationRun(model="qwen3", prompt_version="v1", outcome="error", reason="crashed: X", tool_calls=2),
        ]
    )  # fmt: skip
    db.commit()
    summary = evaluation.generation(db)
    assert (summary["runs"], summary["accepted"]) == (3, 1)
    assert summary["reasons"] == {"tiers": 1, "crashed": 1}
    assert summary["mean_kept_share"] == round((12 / 14 + 11 / 14) / 2, 3)


def test_bot_calibration_ordering(db: Session, client: TestClient) -> None:
    register(client, "alice")
    task = db.scalar(select(Task).where(Task.mode == "ranked", Task.status == "valid"))
    human = _uid(db, "alice")
    for bot, results in (("bot_bronze", ["win", "win"]), ("bot_silver", ["win", "loss"]), ("bot_gold", ["loss"])):
        for result in results:
            m = Match(task_id=task.id, mode="ranked", status="complete", executor_model="m", executor_settings={})
            db.add(m)
            db.flush()
            db.add(MatchPlayer(match_id=m.id, user_id=human, result=result))
            db.add(MatchPlayer(match_id=m.id, user_id=_uid(db, bot), result="loss" if result == "win" else "win"))
    db.commit()
    cal = evaluation.bot_calibration(db)
    assert [cal[b]["human_score"] for b in ("bot_bronze", "bot_silver", "bot_gold")] == [1.0, 0.5, 0.0]
    assert cal["ordering_holds"] is True


def test_ops_latency_tokens_and_errors(db: Session) -> None:
    task = db.scalar(select(Task).where(Task.mode == "ranked", Task.status == "valid"))
    now = utcnow()
    for seconds in (2, 4, 30):
        db.add(
            Match(task_id=task.id, mode="ranked", status="complete", executor_model="m", executor_settings={},
                  judging_started_at=now, completed_at=now + timedelta(seconds=seconds))
        )  # fmt: skip
    db.add_all(
        [
            LLMCall(role="executor", model="m", latency_ms=1),
            LLMCall(role="executor", model="m", latency_ms=1, error="timeout"),
        ]
    )
    db.commit()
    report = evaluation.ops(db)
    assert report["judging_seconds"]["ranked"] == {"matches": 3, "p50": 4.0, "p95": 30.0}
    assert report["llm_calls"]["executor"] == {"calls": 2, "error_rate": 0.5}


def test_report_renders_with_no_data_and_says_pending(db: Session) -> None:
    from scripts.evaluate import render

    report = render(db)
    assert "pending: no labels yet" in report and "E10 ops" in report
