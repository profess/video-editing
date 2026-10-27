"""Two-player winner rules (plans/05): accuracy first, then the 5% shorter-prompt tiebreak, else a draw."""

import pytest
from fastapi.testclient import TestClient
from sqlalchemy.orm import Session

from app.llm import FakeLLMClient
from app.models import Match
from app.scoring import Side, decide, mean_scores
from app.task_bank import address
from tests.conftest import register
from tests.test_lifecycle import _duel


@pytest.mark.parametrize(
    ("a", "b", "results", "decided_by"),
    [
        (Side(1, 0.9, 400), Side(2, 0.8, 100), {1: "win", 2: "loss"}, "accuracy"),  # accuracy beats brevity
        (Side(1, 0.7, 300), Side(2, 0.7, 200), {1: "loss", 2: "win"}, "length"),  # 33% shorter
        (Side(1, 0.7, 200), Side(2, 0.7, 190), {1: "loss", 2: "win"}, "length"),  # exactly 5% shorter
        (Side(1, 0.7, 200), Side(2, 0.7, 191), {1: "draw", 2: "draw"}, "draw"),  # 4.5%: golf doesn't count
        (Side(1, 0.0, 0), Side(2, 0.0, 0), {1: "draw", 2: "draw"}, "draw"),
        (Side(1, 2 / 3, 100), Side(2, 1 - 1 / 3, 300), {1: "win", 2: "loss"}, "length"),  # float-equal accuracy
    ],
)
def test_decide(a: Side, b: Side, results: dict, decided_by: str) -> None:
    outcome = decide(a, b)
    assert outcome.results == results and outcome.decided_by == decided_by


def test_case_that_failed_for_both_players_is_excluded() -> None:
    scores = {1: {10: 1.0, 11: None, 12: 0.0}, 2: {10: 1.0, 11: None, 12: 1.0}}
    assert mean_scores(scores) == {1: 0.5, 2: 1.0}  # case 11 is our failure, not theirs


def test_case_that_failed_for_one_player_counts_as_zero() -> None:
    scores = {1: {10: 1.0, 11: None}, 2: {10: 1.0, 11: 1.0}}
    assert mean_scores(scores) == {1: 0.5, 2: 1.0}


def test_solo_errors_still_count_as_zero() -> None:
    assert mean_scores({1: {10: 1.0, 11: None}}) == {1: 0.5}


def _play(client: TestClient, db: Session, fake: FakeLLMClient, prompts: dict[str, str]) -> Match:
    headers = {name: register(client, name) for name in prompts}
    match_id = _duel(db, *prompts)
    for name, prompt in prompts.items():
        client.post(f"/api/matches/{match_id}/submit", json={"prompt": prompt}, headers=headers[name])
    db.expire_all()
    return db.get(Match, match_id)


def test_better_prompt_wins_a_real_match(client: TestClient, db: Session, fake_llm: FakeLLMClient) -> None:
    hidden = address.TASK.hidden
    # Alice's prompt gets every case right; Bob's gets the first half right.
    fake_llm.handler = (
        lambda role, system, user: next(c.expected for c in hidden if c.input == user)
        if (system == "alice" or user in {c.input for c in hidden[:5]})
        else "wrong"
    )
    match = _play(client, db, fake_llm, {"alice": "alice", "bob": "bob"})
    assert match.status == "complete" and match.decided_by == "accuracy"
    by_name = {p.user.username: p for p in match.players}
    assert by_name["alice"].result == "win" and by_name["alice"].final_score == 1.0
    assert by_name["bob"].result == "loss" and by_name["bob"].final_score == 0.5


def test_equal_accuracy_goes_to_the_shorter_prompt(client: TestClient, db: Session, fake_llm: FakeLLMClient) -> None:
    fake_llm.default = "wrong"
    match = _play(client, db, fake_llm, {"alice": "x" * 200, "bob": "y" * 100})
    by_name = {p.user.username: p for p in match.players}
    assert match.decided_by == "length"
    assert (by_name["alice"].result, by_name["bob"].result) == ("loss", "win")


def test_shared_provider_failure_does_not_decide_the_match(
    client: TestClient, db: Session, fake_llm: FakeLLMClient
) -> None:
    hidden = address.TASK.hidden
    # Case 0 times out for everyone; otherwise both prompts are perfect and the same length.
    fake_llm.handler = lambda role, system, user: (
        "!error:timeout" if user == hidden[0].input else next(c.expected for c in hidden if c.input == user)
    )
    match = _play(client, db, fake_llm, {"alice": "a" * 50, "bob": "b" * 50})
    assert match.status == "complete" and match.decided_by == "draw"
    assert {p.final_score for p in match.players} == {1.0}


def test_opponent_score_and_reason_shown_after_the_match(
    client: TestClient, db: Session, fake_llm: FakeLLMClient
) -> None:
    fake_llm.default = "wrong"
    headers = {name: register(client, name) for name in ("alice", "bob")}
    match_id = _duel(db, "alice", "bob")
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "x" * 200}, headers=headers["alice"])
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "y" * 100}, headers=headers["bob"])
    view = client.get(f"/api/matches/{match_id}", headers=headers["alice"]).json()
    assert view["result"] == "loss" and view["decided_by"] == "length"
    assert view["opponent_score"] == 0.0
    assert all(r["opponent_score"] == 0.0 for r in view["results"])


def test_both_prompts_visible_only_after_the_match(client: TestClient, db: Session, fake_llm: FakeLLMClient) -> None:
    fake_llm.default = "wrong"
    headers = {name: register(client, name) for name in ("alice", "bob")}
    match_id = _duel(db, "alice", "bob")
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "alice's secret prompt"}, headers=headers["alice"])
    waiting = client.get(f"/api/matches/{match_id}", headers=headers["bob"])
    assert waiting.json()["opponent_prompt"] is None and "alice's secret prompt" not in waiting.text
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "bob's prompt"}, headers=headers["bob"])
    after = client.get(f"/api/matches/{match_id}", headers=headers["bob"]).json()
    assert after["status"] == "complete" and after["opponent_prompt"] == "alice's secret prompt"
    assert client.get(f"/api/matches/{match_id}", headers=headers["alice"]).json()["opponent_prompt"] == "bob's prompt"
