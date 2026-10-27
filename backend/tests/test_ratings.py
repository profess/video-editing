"""Elo (plans/09): formula, K schedule, bots, idempotency, concurrency, and the leaderboard/profile views."""

import os
import threading

import pytest
from fastapi.testclient import TestClient
from sqlalchemy import func, select
from sqlalchemy.exc import IntegrityError
from sqlalchemy.orm import Session, sessionmaker

from app import ratings
from app.config import settings
from app.db import utcnow
from app.models import Match, MatchPlayer, RatingHistory, Task, User
from app.ratings import expected, k_factor
from tests.conftest import register


def _user(db: Session, name: str) -> User:
    return db.scalar(select(User).where(User.username == name))


def _finished(db: Session, results: dict[str, str], status: str = "complete", mode: str = "ranked") -> int:
    """A finished match between two existing users with the given results."""
    task = db.scalar(select(Task).where(Task.mode == "ranked", Task.status == "valid"))
    match = Match(task_id=task.id, mode=mode, status=status, executor_model="m", executor_settings={})
    db.add(match)
    db.flush()
    for name, result in results.items():
        db.add(MatchPlayer(match_id=match.id, user_id=_user(db, name).id, result=result, submitted_at=utcnow()))
    db.commit()
    return match.id


@pytest.fixture
def players(client: TestClient) -> dict[str, dict]:
    return {name: register(client, name) for name in ("alice", "bob")}


# --- formula --------------------------------------------------------------------------------------------------


def test_expected_score_known_values() -> None:
    assert expected(1200, 1200) == 0.5
    assert expected(1000, 1400) == pytest.approx(1 / 11)  # 400-point underdog


def test_k_schedule() -> None:
    assert k_factor(0, vs_bot=False) == 40 and k_factor(9, vs_bot=False) == 40
    assert k_factor(10, vs_bot=False) == 20
    assert k_factor(0, vs_bot=True) == 20 and k_factor(10, vs_bot=True) == 10


def test_equal_ratings_win_is_plus_half_k(players, db: Session) -> None:
    ratings.apply(db, _finished(db, {"alice": "win", "bob": "loss"}))
    db.expire_all()
    assert (_user(db, "alice").rating, _user(db, "bob").rating) == (1220, 1180)  # zero-sum


def test_underdog_win_gains_about_091_k(players, db: Session) -> None:
    _user(db, "alice").rating = 1000
    _user(db, "bob").rating = 1400
    db.commit()
    ratings.apply(db, _finished(db, {"alice": "win", "bob": "loss"}))
    db.expire_all()
    assert _user(db, "alice").rating == round(1000 + 40 * (1 - 1 / 11))  # +36


def test_draw_between_equals_changes_nothing(players, db: Session) -> None:
    ratings.apply(db, _finished(db, {"alice": "draw", "bob": "draw"}))
    db.expire_all()
    assert _user(db, "alice").rating == _user(db, "bob").rating == 1200
    assert _user(db, "alice").games_played == 1


def test_k_drops_after_ten_games(players, db: Session) -> None:
    _user(db, "alice").games_played = 10
    db.commit()
    ratings.apply(db, _finished(db, {"alice": "win", "bob": "loss"}))
    db.expire_all()
    assert _user(db, "alice").rating == 1210 and _user(db, "bob").rating == 1180


def test_bot_games_count_half_and_bots_never_move(players, db: Session) -> None:
    ratings.apply(db, _finished(db, {"alice": "win", "bot_silver": "loss"}))
    db.expire_all()
    assert _user(db, "alice").rating == 1210  # K/2 = 20 → +10
    assert _user(db, "bot_silver").rating == 1200 and _user(db, "bot_silver").games_played == 0


def test_forfeit_is_rated(players, db: Session) -> None:
    ratings.apply(db, _finished(db, {"alice": "win", "bob": "loss"}, status="forfeit"))
    db.expire_all()
    assert _user(db, "alice").rating == 1220


@pytest.mark.parametrize(("status", "mode"), [("void", "ranked"), ("judge_failed", "ranked"), ("complete", "practice")])
def test_matches_that_never_change_ratings(players, db: Session, status: str, mode: str) -> None:
    results = {"alice": "win", "bob": "loss"} if status == "complete" else {"alice": None, "bob": None}
    assert ratings.apply(db, _finished(db, results, status=status, mode=mode)) is False
    db.expire_all()
    assert _user(db, "alice").rating == 1200


# --- exactly once ---------------------------------------------------------------------------------------------


def test_applying_twice_is_a_no_op(players, db: Session) -> None:
    match_id = _finished(db, {"alice": "win", "bob": "loss"})
    assert ratings.apply(db, match_id) is True
    assert ratings.apply(db, match_id) is False
    db.expire_all()
    assert _user(db, "alice").rating == 1220
    assert db.scalar(select(func.count()).select_from(RatingHistory)) == 2


def test_rating_history_is_unique_per_user_and_match(players, db: Session) -> None:
    match_id = _finished(db, {"alice": "win", "bob": "loss"})
    ratings.apply(db, match_id)
    db.add(RatingHistory(user_id=_user(db, "alice").id, match_id=match_id, old_rating=1, new_rating=2, k_factor=40))
    with pytest.raises(IntegrityError):
        db.commit()


def test_pending_pass_rates_what_was_missed(players, db: Session) -> None:
    first = _finished(db, {"alice": "win", "bob": "loss"})
    second = _finished(db, {"alice": "loss", "bob": "win"}, status="forfeit")
    assert ratings.apply_pending(db) == [first, second]
    assert ratings.apply_pending(db) == []


@pytest.mark.skipif(not os.environ.get("TEST_DATABASE_URL"), reason="needs MariaDB row locks")
def test_concurrent_matches_sharing_a_player_lose_no_update(client: TestClient, session_factory: sessionmaker) -> None:
    for name in ("alice", "bob", "carol"):
        register(client, name)
    with session_factory() as db:
        m1 = _finished(db, {"alice": "win", "bob": "loss"})
        m2 = _finished(db, {"alice": "win", "carol": "loss"})
    barrier = threading.Barrier(2)

    def run(match_id: int) -> None:
        with session_factory() as db:
            barrier.wait()
            ratings.apply(db, match_id)

    threads = [threading.Thread(target=run, args=(m,)) for m in (m1, m2)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    with session_factory() as db:
        alice = _user(db, "alice")
        assert alice.games_played == 2  # both updates landed
        assert alice.rating == 1220 + round(40 * (1 - expected(1220, 1200)))  # second applied on top of first


# --- views ----------------------------------------------------------------------------------------------------


def test_match_view_shows_the_rating_change(players, client: TestClient, db: Session) -> None:
    match_id = _finished(db, {"alice": "win", "bob": "loss"})
    ratings.apply(db, match_id)
    view = client.get(f"/api/matches/{match_id}", headers=players["alice"]).json()
    assert (view["elo_delta"], view["new_rating"]) == (20, 1220)


def test_leaderboard_excludes_bots_and_new_players(players, client: TestClient, db: Session) -> None:
    for _ in range(settings.leaderboard_min_games):
        ratings.apply(db, _finished(db, {"alice": "win", "bob": "loss"}))
    register(client, "newbie")
    board = client.get("/api/leaderboard", headers=players["alice"]).json()
    assert [r["username"] for r in board["players"]] == ["alice", "bob"]
    assert board["players"][0] | {"rating": 0} == {
        "rank": 1,
        "username": "alice",
        "rating": 0,
        "games_played": 5,
        "wins": 5,
        "draws": 0,
        "losses": 0,
    }
    assert [b["username"] for b in board["bots"]] == ["bot_bronze", "bot_silver", "bot_gold"]
    assert board["next_cursor"] is None


def test_leaderboard_pages(players, client: TestClient, db: Session) -> None:
    for _ in range(settings.leaderboard_min_games):
        ratings.apply(db, _finished(db, {"alice": "win", "bob": "loss"}))
    first = client.get("/api/leaderboard?limit=1", headers=players["alice"]).json()
    assert [r["username"] for r in first["players"]] == ["alice"] and first["next_cursor"] == 1
    second = client.get("/api/leaderboard?limit=1&cursor=1", headers=players["alice"]).json()
    assert [(r["rank"], r["username"]) for r in second["players"]] == [(2, "bob")]


def test_profile_and_history(players, client: TestClient, db: Session) -> None:
    ratings.apply(db, _finished(db, {"alice": "win", "bob": "loss"}))
    ratings.apply(db, _finished(db, {"alice": "draw", "bob": "draw"}))
    profile = client.get("/api/users/ALICE", headers=players["bob"]).json()
    assert (profile["wins"], profile["draws"], profile["losses"], profile["games_played"]) == (1, 1, 0, 2)
    assert [p["rating"] for p in profile["history"]] == [1220, profile["rating"]]
    assert profile["rank"] is None  # fewer than 5 games
    assert client.get("/api/users/nobody", headers=players["bob"]).status_code == 404

    mine = client.get("/api/me/matches", headers=players["alice"]).json()
    assert [(m["result"], m["elo_delta"], m["opponent"]) for m in mine][-1] == ("win", 20, "bob")
