"""Match lifecycle (plans/07): state machine, drafts, deadlines, sweeper, two-player submits, recovery."""

import asyncio
import os
import threading
from datetime import timedelta

import pytest
from fastapi.testclient import TestClient
from sqlalchemy import select
from sqlalchemy.orm import Session, sessionmaker

from app import lifecycle
from app.db import utcnow
from app.judging import INFLIGHT, judge_match
from app.llm import FakeLLMClient, executor_settings
from app.models import Match, MatchPlayer, Task, User
from app.task_bank import address
from tests.conftest import register

TASK = address.TASK


def _task(db: Session) -> Task:
    return db.scalar(select(Task).where(Task.slug == TASK.slug))


def _user(db: Session, name: str) -> User:
    return db.scalar(select(User).where(User.username == name))


def _duel(db: Session, *names: str, deadline_in: timedelta | None = timedelta(minutes=5)) -> int:
    """A WRITING match with these players (plans/08 creates these; tests build them directly)."""
    match = Match(
        task_id=_task(db).id,
        mode="practice",
        executor_model="qwen3-small",
        executor_settings=executor_settings(),
        deadline=utcnow() + deadline_in if deadline_in is not None else None,
    )
    db.add(match)
    db.flush()
    for name in names:
        db.add(MatchPlayer(match_id=match.id, user_id=_user(db, name).id))
    db.commit()
    return match.id


def _expire(db: Session, match_id: int, ago: timedelta = timedelta(seconds=10)) -> None:
    db.get(Match, match_id).deadline = utcnow() - ago
    db.commit()


@pytest.fixture
def two(client: TestClient) -> tuple[dict, dict]:
    return register(client, "alice"), register(client, "bob")


# --- state machine --------------------------------------------------------------------------------------------


def test_transitions_are_conditional_and_checked(client: TestClient, two, db: Session) -> None:
    match_id = _duel(db, "alice", "bob")
    assert lifecycle.transition(db, match_id, "writing", "judging") is True
    assert lifecycle.transition(db, match_id, "writing", "judging") is False  # someone already moved it
    db.commit()
    with pytest.raises(ValueError):
        lifecycle.transition(db, match_id, "judging", "writing")
    with pytest.raises(ValueError):
        lifecycle.transition(db, match_id, "complete", "judging")
    match = db.get(Match, match_id)
    db.refresh(match)
    assert match.judging_started_at is not None


# --- drafts ---------------------------------------------------------------------------------------------------


def test_draft_is_saved_and_returned_to_its_owner_only(client: TestClient, two, db: Session) -> None:
    alice, bob = two
    match_id = _duel(db, "alice", "bob")
    res = client.put(f"/api/matches/{match_id}/draft", json={"prompt": "secret draft"}, headers=alice)
    assert res.status_code == 204
    mine = client.get(f"/api/matches/{match_id}", headers=alice).json()
    assert mine["prompt"] == "secret draft" and mine["submitted"] is False
    theirs = client.get(f"/api/matches/{match_id}", headers=bob)
    assert "secret draft" not in theirs.text
    assert theirs.json()["opponent_submitted"] is False


def test_draft_rules(client: TestClient, two, db: Session) -> None:
    alice, _ = two
    match_id = _duel(db, "alice", "bob")
    url = f"/api/matches/{match_id}/draft"
    assert client.put(url, json={"prompt": ""}, headers=alice).status_code == 204  # clearing is fine
    assert client.put(url, json={"prompt": "x" * (TASK.max_prompt_chars + 1)}, headers=alice).status_code == 422
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "final"}, headers=alice)
    assert client.put(url, json={"prompt": "late edit"}, headers=alice).status_code == 409
    assert client.get(f"/api/matches/{match_id}", headers=alice).json()["prompt"] == "final"


def test_draft_and_submit_rejected_after_deadline_plus_grace(client: TestClient, two, db: Session) -> None:
    alice, _ = two
    match_id = _duel(db, "alice", "bob")
    _expire(db, match_id)
    assert client.put(f"/api/matches/{match_id}/draft", json={"prompt": "p"}, headers=alice).status_code == 409
    res = client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=alice)
    assert res.status_code == 409 and "deadline" in res.json()["detail"]


def test_submit_within_grace_is_accepted(client: TestClient, two, db: Session) -> None:
    alice, _ = two
    match_id = _duel(db, "alice", "bob")
    _expire(db, match_id, ago=timedelta(seconds=1))  # grace is 3s
    assert client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=alice).status_code == 202


# --- two players ----------------------------------------------------------------------------------------------


def test_match_waits_for_every_player_then_judges_both(
    client: TestClient, two, db: Session, fake_llm: FakeLLMClient
) -> None:
    alice, bob = two
    match_id = _duel(db, "alice", "bob")
    first = client.post(f"/api/matches/{match_id}/submit", json={"prompt": "alice prompt"}, headers=alice)
    assert first.json()["status"] == "writing"
    assert fake_llm.calls == []  # nothing runs until both are in
    bob_view = client.get(f"/api/matches/{match_id}", headers=bob)
    assert bob_view.json()["opponent_submitted"] is True
    assert "alice prompt" not in bob_view.text  # plans/13 T5

    second = client.post(f"/api/matches/{match_id}/submit", json={"prompt": "bob prompt"}, headers=bob)
    assert second.json()["status"] == "judging"
    assert {c["system"] for c in fake_llm.calls} == {"alice prompt", "bob prompt"}
    assert len(fake_llm.calls) == 2 * len(TASK.hidden)
    assert client.get(f"/api/matches/{match_id}", headers=alice).json()["status"] == "complete"


def test_simultaneous_submits_start_judging_exactly_once(client: TestClient, two, db: Session) -> None:
    match_id = _duel(db, "alice", "bob")
    for p in db.get(Match, match_id).players:
        p.prompt_text, p.submitted_at = "p", utcnow()
    db.commit()
    # Both submit handlers re-check after committing; only one transition may win.
    assert [lifecycle.start_judging_if_ready(db, match_id), lifecycle.start_judging_if_ready(db, match_id)] == [
        True,
        False,
    ]


def test_double_submit_keeps_the_first_prompt(client: TestClient, two, db: Session) -> None:
    alice, _ = two
    match_id = _duel(db, "alice", "bob")
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "first"}, headers=alice)
    assert client.post(f"/api/matches/{match_id}/submit", json={"prompt": "second"}, headers=alice).status_code == 409
    assert client.get(f"/api/matches/{match_id}", headers=alice).json()["prompt"] == "first"


# --- deadline sweeper -----------------------------------------------------------------------------------------


def _drafts(db: Session, match_id: int, **drafts: str) -> None:
    for p in db.get(Match, match_id).players:
        if p.user.username in drafts:
            p.prompt_text = drafts[p.user.username]
    db.commit()


def test_sweep_auto_submits_drafts_and_judges(client: TestClient, two, db: Session) -> None:
    match_id = _duel(db, "alice", "bob")
    _drafts(db, match_id, alice="alice draft", bob="bob draft")
    _expire(db, match_id)
    assert lifecycle.sweep(db) == [match_id]
    match = db.get(Match, match_id)
    db.refresh(match)
    assert match.status == "judging"
    for p in match.players:
        db.refresh(p)
        assert p.auto_submitted and p.submitted_at == match.deadline and p.prompt_chars == len(p.prompt_text)


def test_sweep_forfeits_the_player_without_a_draft(client: TestClient, two, db: Session) -> None:
    alice, bob = two
    match_id = _duel(db, "alice", "bob")
    _drafts(db, match_id, alice="alice draft", bob="   ")  # whitespace is not a prompt
    _expire(db, match_id)
    assert lifecycle.sweep(db) == []
    alice_view = client.get(f"/api/matches/{match_id}", headers=alice).json()
    assert alice_view["status"] == "forfeit" and alice_view["result"] == "win"
    bob_view = client.get(f"/api/matches/{match_id}", headers=bob).json()
    assert bob_view["status"] == "forfeit" and bob_view["result"] == "loss"


def test_sweep_voids_when_nobody_wrote_anything(client: TestClient, two, db: Session) -> None:
    match_id = _duel(db, "alice", "bob")
    _expire(db, match_id)
    lifecycle.sweep(db)
    db.expire_all()
    assert db.get(Match, match_id).status == "void"


def test_sweep_ignores_untimed_and_in_grace_matches(client: TestClient, two, db: Session) -> None:
    untimed = _duel(db, "alice", deadline_in=None)
    in_grace = _duel(db, "bob")
    _expire(db, in_grace, ago=timedelta(seconds=1))
    assert lifecycle.sweep(db) == []
    db.expire_all()
    assert db.get(Match, untimed).status == db.get(Match, in_grace).status == "writing"


def test_solo_timed_match_with_a_draft_is_judged(client: TestClient, two, db: Session) -> None:
    match_id = _duel(db, "alice")
    _drafts(db, match_id, alice="solo draft")
    _expire(db, match_id)
    assert lifecycle.sweep(db) == [match_id]


# --- recovery -------------------------------------------------------------------------------------------------


def test_stuck_judging_is_found_unless_running_here(client: TestClient, two, db: Session) -> None:
    match_id = _duel(db, "alice")
    lifecycle.transition(db, match_id, "writing", "judging")
    db.commit()
    assert lifecycle.stuck_judging(db) == []  # just started
    later = utcnow() + timedelta(minutes=10)
    assert lifecycle.stuck_judging(db, now=later) == [match_id]
    assert lifecycle.stuck_judging(db, now=later, skip={match_id}) == []


def test_recovered_match_is_judged_once(
    client: TestClient, two, db: Session, session_factory: sessionmaker, fake_llm: FakeLLMClient
) -> None:
    alice, _ = two
    match_id = _duel(db, "alice")
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=alice)  # judged inline
    calls = len(fake_llm.calls)
    asyncio.run(judge_match(match_id, session_factory, fake_llm))  # a late recovery run is a no-op
    assert len(fake_llm.calls) == calls
    assert match_id not in INFLIGHT


def test_drafts_are_never_judged(
    client: TestClient, two, db: Session, session_factory: sessionmaker, fake_llm: FakeLLMClient
) -> None:
    match_id = _duel(db, "alice", "bob")
    # Force judging with only alice submitted while bob has a draft: the draft must not be run.
    for p in db.get(Match, match_id).players:
        if p.user.username == "alice":
            p.prompt_text, p.submitted_at = "alice prompt", utcnow()
        else:
            p.prompt_text = "bob draft"
    lifecycle.transition(db, match_id, "writing", "judging")
    db.commit()
    asyncio.run(judge_match(match_id, session_factory, fake_llm))
    assert {c["system"] for c in fake_llm.calls} == {"alice prompt"}


def test_match_view_reports_server_time_and_deadline(client: TestClient, two, db: Session) -> None:
    alice, _ = two
    match_id = _duel(db, "alice", "bob")
    view = client.get(f"/api/matches/{match_id}", headers=alice).json()
    assert view["deadline"] is not None and view["server_time"] < view["deadline"]


@pytest.mark.skipif(not os.environ.get("TEST_DATABASE_URL"), reason="needs MariaDB")
def test_racing_transitions_on_mariadb_settle_without_errors(
    client: TestClient, two, db: Session, session_factory: sessionmaker
) -> None:
    # Both racers read the match first, then try the same conditional UPDATE (as two submit handlers do).
    match_id = _duel(db, "alice", "bob")
    barrier = threading.Barrier(2)
    outcomes: list[bool] = []
    errors: list[Exception] = []

    def race() -> None:
        try:
            with session_factory() as s:
                assert s.get(Match, match_id).status == "writing"
                barrier.wait()
                outcomes.append(lifecycle.transition(s, match_id, "writing", "judging"))
                s.commit()
        except Exception as e:  # noqa: BLE001 - collected and asserted below
            errors.append(e)

    threads = [threading.Thread(target=race) for _ in range(2)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    assert errors == [] and sorted(outcomes) == [False, True]
