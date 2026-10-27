"""Ranked queue and bots (plans/08)."""

import asyncio
import os
import random
import threading
from datetime import timedelta

import pytest
from fastapi.testclient import TestClient
from sqlalchemy import func, select
from sqlalchemy.orm import Session, sessionmaker

from app import matchmaking
from app.config import settings
from app.db import utcnow
from app.judging import judge_match
from app.llm import FakeLLMClient
from app.models import BotPrompt, Match, MatchPlayer, QueueEntry, Task, User
from app.task_bank import TASKS
from tests.conftest import register

RNG = random.Random(7)


def _later(seconds: float):
    return utcnow() + timedelta(seconds=seconds)


def _rate(db: Session, name: str, rating: int) -> None:
    db.scalar(select(User).where(User.username == name)).rating = rating
    db.commit()


def _match_players(db: Session, match_id: int) -> dict[str, MatchPlayer]:
    db.expire_all()
    return {p.user.username: p for p in db.get(Match, match_id).players}


# --- endpoints ------------------------------------------------------------------------------------------------


def test_join_poll_leave(client: TestClient, auth: dict) -> None:
    joined = client.post("/api/queue", headers=auth)
    assert joined.status_code == 201
    assert joined.json() | {"waited_s": 0} == {
        "queued": True,
        "waited_s": 0,
        "window": 100,
        "bot_in_s": settings.bot_wait_s,
        "match_id": None,
    }
    assert client.post("/api/queue", headers=auth).status_code == 409
    assert client.get("/api/queue", headers=auth).json()["queued"] is True
    assert client.delete("/api/queue", headers=auth).status_code == 204
    assert client.get("/api/queue", headers=auth).json() == {
        "queued": False,
        "waited_s": None,
        "window": None,
        "bot_in_s": None,
        "match_id": None,
    }


def test_cannot_queue_during_an_active_ranked_match(client: TestClient, auth: dict, db: Session) -> None:
    client.post("/api/queue", headers=auth)
    matchmaking.tick(db, now=_later(settings.bot_wait_s + 1), rng=RNG)
    assert client.get("/api/queue", headers=auth).json()["match_id"] is not None
    assert client.post("/api/queue", headers=auth).status_code == 409


# --- pairing --------------------------------------------------------------------------------------------------


def test_two_humans_in_window_are_paired(client: TestClient, db: Session) -> None:
    alice, bob = register(client, "alice"), register(client, "bob")
    client.post("/api/queue", headers=alice)
    client.post("/api/queue", headers=bob)
    [match_id] = matchmaking.tick(db, rng=RNG)

    players = _match_players(db, match_id)
    assert set(players) == {"alice", "bob"}
    match = db.get(Match, match_id)
    assert match.mode == "ranked" and match.status == "writing"
    assert match.deadline == match.started_at + timedelta(seconds=settings.writing_time_s)
    assert db.scalar(select(func.count()).select_from(QueueEntry)) == 0
    assert client.get("/api/queue", headers=alice).json()["match_id"] == match_id


def test_window_widens_with_waiting(client: TestClient, db: Session) -> None:
    alice, bob = register(client, "alice"), register(client, "bob")
    _rate(db, "bob", 1450)  # 250 apart
    client.post("/api/queue", headers=alice)
    client.post("/api/queue", headers=bob)
    assert matchmaking.tick(db, now=_later(1), rng=RNG) == []  # ±100, and too early for a bot
    [match_id] = matchmaking.tick(db, now=_later(20), rng=RNG)  # ±300 now
    assert set(_match_players(db, match_id)) == {"alice", "bob"}


def test_bot_after_the_wait_closest_rating(client: TestClient, db: Session) -> None:
    alice = register(client, "alice")
    client.post("/api/queue", headers=alice)
    assert matchmaking.tick(db, now=_later(settings.bot_wait_s - 1), rng=RNG) == []
    [match_id] = matchmaking.tick(db, now=_later(settings.bot_wait_s + 0.5), rng=RNG)

    players = _match_players(db, match_id)
    assert set(players) == {"alice", "bot_silver"}  # 1200 → silver (1200)
    bot = players["bot_silver"]
    task = db.get(Match, match_id).task
    expected = db.scalar(
        select(BotPrompt.prompt_text).where(BotPrompt.task_id == task.id, BotPrompt.bot_user_id == bot.user_id)
    )
    assert bot.prompt_text == expected and bot.submitted_at is None
    started = db.get(Match, match_id).started_at
    fraction = (bot.bot_finish_at - started) / timedelta(seconds=settings.writing_time_s)
    assert settings.bot_finish_min <= fraction <= settings.bot_finish_max


def test_low_rated_player_gets_the_bronze_bot(client: TestClient, db: Session) -> None:
    alice = register(client, "alice")
    _rate(db, "alice", 950)
    client.post("/api/queue", headers=alice)
    [match_id] = matchmaking.tick(db, now=_later(settings.bot_wait_s + 1), rng=RNG)
    assert "bot_bronze" in _match_players(db, match_id)


def test_stale_entries_are_dropped(client: TestClient, db: Session) -> None:
    alice = register(client, "alice")
    client.post("/api/queue", headers=alice)
    matchmaking.tick(db, now=_later(settings.queue_stale_s + 5), rng=RNG)
    assert db.scalar(select(func.count()).select_from(QueueEntry)) == 0


def test_no_back_to_back_rematch(client: TestClient, db: Session) -> None:
    alice, bob, carol = register(client, "alice"), register(client, "bob"), register(client, "carol")
    client.post("/api/queue", headers=alice)
    client.post("/api/queue", headers=bob)
    [first] = matchmaking.tick(db, rng=RNG)
    for p in db.get(Match, first).players:
        p.prompt_text, p.submitted_at = "p", utcnow()
    db.get(Match, first).status = "complete"
    db.commit()

    for h in (alice, bob, carol):
        client.post("/api/queue", headers=h)
    [second] = matchmaking.tick(db, rng=RNG)
    pair = set(_match_players(db, second))
    assert pair != {"alice", "bob"} and "carol" in pair


def test_task_choice_prefers_unseen_then_least_recent(client: TestClient, db: Session) -> None:
    register(client, "alice")
    alice = db.scalar(select(User).where(User.username == "alice"))
    valid = list(db.scalars(select(Task).where(Task.status == "valid", Task.mode == "ranked")))
    assert len(valid) == sum(t.status == "valid" for t in TASKS)
    seen: list[int] = []
    for i in range(len(valid)):
        task = matchmaking.choose_task(db, [alice.id], need_bot_prompts=True, rng=RNG)
        assert task.id not in seen  # unseen first
        seen.append(task.id)
        match = Match(task_id=task.id, mode="ranked", executor_model="m", executor_settings={})
        match.started_at = utcnow() + timedelta(minutes=i)
        db.add(match)
        db.flush()
        db.add(MatchPlayer(match_id=match.id, user_id=alice.id))
        db.commit()
    # Everything seen: repeat the one seen longest ago.
    assert matchmaking.choose_task(db, [alice.id], need_bot_prompts=True, rng=RNG).id == seen[0]


def test_rejected_tasks_are_never_chosen(client: TestClient, db: Session) -> None:
    register(client, "alice")
    alice = db.scalar(select(User).where(User.username == "alice"))
    rejected = {t.slug for t in TASKS if t.status == "rejected"}
    for _ in range(20):
        assert matchmaking.choose_task(db, [alice.id], need_bot_prompts=True, rng=random.Random()).slug not in rejected


# --- bots submitting, and a full match ------------------------------------------------------------------------


def test_bot_submits_at_its_finish_time(client: TestClient, db: Session) -> None:
    alice = register(client, "alice")
    client.post("/api/queue", headers=alice)
    [match_id] = matchmaking.tick(db, now=_later(settings.bot_wait_s + 1), rng=RNG)
    bot = next(p for p in _match_players(db, match_id).values() if p.user.is_bot)
    assert matchmaking.bot_submits(db, now=bot.bot_finish_at - timedelta(seconds=1)) == []
    assert matchmaking.bot_submits(db, now=bot.bot_finish_at + timedelta(seconds=1)) == []  # alice hasn't submitted
    bot = next(p for p in _match_players(db, match_id).values() if p.user.is_bot)
    assert bot.submitted_at == bot.bot_finish_at and bot.prompt_chars == len(bot.prompt_text)
    assert db.get(Match, match_id).status == "writing"


def test_full_ranked_match_against_a_bot(
    client: TestClient, db: Session, session_factory: sessionmaker, fake_llm: FakeLLMClient
) -> None:
    alice = register(client, "alice")
    client.post("/api/queue", headers=alice)
    [match_id] = matchmaking.tick(db, now=_later(settings.bot_wait_s + 1), rng=RNG)
    task = db.get(Match, match_id).task
    answers = {c.input: c.expected for c in task.cases if c.is_hidden}
    fake_llm.handler = lambda role, system, user: answers[user] if system == "alice's prompt" else "wrong"

    res = client.post(f"/api/matches/{match_id}/submit", json={"prompt": "alice's prompt"}, headers=alice)
    assert res.json()["status"] == "writing"  # waiting for the bot
    bot = next(p for p in _match_players(db, match_id).values() if p.user.is_bot)
    [ready] = matchmaking.bot_submits(db, now=bot.bot_finish_at + timedelta(seconds=1))
    asyncio.run(judge_match(ready, session_factory, fake_llm))

    view = client.get(f"/api/matches/{match_id}", headers=alice).json()
    assert view["status"] == "complete" and view["result"] == "win" and view["decided_by"] == "accuracy"
    assert view["opponent"]["is_bot"] is True
    assert view["final_score"] == 1.0 and view["opponent_score"] == 0.0
    # Ranked never reveals expected outputs (plans/07).
    assert all(r["expected"] == "" for r in view["results"])
    body = client.get(f"/api/matches/{match_id}", headers=alice).text
    for expected in answers.values():
        if expected not in task.instructions:  # label tasks list their labels in the visible instructions
            assert expected not in body


def test_opponent_bot_prompt_is_not_visible_while_writing(client: TestClient, db: Session) -> None:
    alice = register(client, "alice")
    client.post("/api/queue", headers=alice)
    [match_id] = matchmaking.tick(db, now=_later(settings.bot_wait_s + 1), rng=RNG)
    bot = next(p for p in _match_players(db, match_id).values() if p.user.is_bot)
    assert bot.prompt_text not in client.get(f"/api/matches/{match_id}", headers=alice).text


# --- concurrency on the real database -------------------------------------------------------------------------


@pytest.mark.skipif(not os.environ.get("TEST_DATABASE_URL"), reason="needs MariaDB row locks")
def test_concurrent_ticks_never_double_pair(client: TestClient, session_factory: sessionmaker) -> None:
    for name in ("alice", "bob", "carol", "dave"):
        client.post("/api/queue", headers=register(client, name))
    barrier = threading.Barrier(2)
    created: list[int] = []

    def run() -> None:
        with session_factory() as db:
            barrier.wait()
            created.extend(matchmaking.tick(db, rng=random.Random()))

    threads = [threading.Thread(target=run) for _ in range(2)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()

    with session_factory() as db:
        rows = db.execute(select(MatchPlayer.user_id).where(MatchPlayer.match_id.in_(created))).scalars().all()
    assert len(rows) == len(set(rows)) == 4  # four players, each in exactly one match
    assert len(created) == 2
