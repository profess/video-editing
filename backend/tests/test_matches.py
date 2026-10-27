import asyncio

from fastapi.testclient import TestClient
from sqlalchemy import func, select
from sqlalchemy.orm import Session, sessionmaker

from app.judging import judge_match
from app.llm import FakeLLMClient
from app.models import CaseResult, TaskCase
from app.seed import INVOICE_CASES
from tests.conftest import register

HIDDEN = [(i, e) for i, e, hidden in INVOICE_CASES if hidden]


def _start(client: TestClient, auth: dict) -> int:
    task_id = client.get("/api/tasks", headers=auth).json()[0]["id"]
    res = client.post("/api/matches", json={"task_id": task_id}, headers=auth)
    assert res.status_code == 201
    return res.json()["id"]


def test_task_detail_never_exposes_hidden_cases(client: TestClient, auth: dict) -> None:
    task_id = client.get("/api/tasks", headers=auth).json()[0]["id"]
    res = client.get(f"/api/tasks/{task_id}", headers=auth)
    body = res.text
    assert res.json()["hidden_case_count"] == len(HIDDEN)
    for case_input, expected in HIDDEN:
        assert case_input not in body
        assert expected not in body


def test_perfect_prompt_scores_one(client: TestClient, auth: dict, fake_llm: FakeLLMClient) -> None:
    fake_llm.responses = dict(HIDDEN)
    match_id = _start(client, auth)

    res = client.post(f"/api/matches/{match_id}/submit", json={"prompt": "extract it"}, headers=auth)
    assert res.status_code == 202

    # TestClient runs background tasks before returning, so judging is done.
    match = client.get(f"/api/matches/{match_id}", headers=auth).json()
    assert match["status"] == "complete"
    assert match["final_score"] == 1.0
    assert match["prompt_chars"] == len("extract it")
    assert [r["case_number"] for r in match["results"]] == list(range(1, len(HIDDEN) + 1))


def test_partial_score_and_errors_shown_per_case(client: TestClient, auth: dict, fake_llm: FakeLLMClient) -> None:
    (first_in, first_exp), (second_in, _), *_ = HIDDEN
    fake_llm.responses = {first_in: first_exp, second_in: "!error:timeout"}
    fake_llm.default = "wrong"
    match_id = _start(client, auth)
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=auth)

    match = client.get(f"/api/matches/{match_id}", headers=auth).json()
    assert match["status"] == "complete"
    assert match["final_score"] == 1 / len(HIDDEN)
    assert [r["error"] for r in match["results"]].count("timeout") == 1


def test_mostly_failed_llm_calls_void_the_match(client: TestClient, auth: dict, fake_llm: FakeLLMClient) -> None:
    fake_llm.default = "!error:connection_error"
    match_id = _start(client, auth)
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=auth)

    match = client.get(f"/api/matches/{match_id}", headers=auth).json()
    assert match["status"] == "judge_failed"
    assert match["final_score"] is None


def test_executor_sees_only_prompt_and_one_input(client: TestClient, auth: dict, fake_llm: FakeLLMClient) -> None:
    match_id = _start(client, auth)
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "my prompt"}, headers=auth)

    assert len(fake_llm.calls) == len(HIDDEN)
    sent_inputs = {c["user"] for c in fake_llm.calls}
    assert sent_inputs == {i for i, _ in HIDDEN}
    for call in fake_llm.calls:
        assert call["system"] == "my prompt"
        assert call["settings"]["enable_thinking"] is False
        for _, expected in HIDDEN:
            assert expected not in call["system"] + call["user"]


def test_results_hidden_until_judged(client: TestClient, auth: dict) -> None:
    match_id = _start(client, auth)
    match = client.get(f"/api/matches/{match_id}", headers=auth).json()
    assert match["status"] == "writing"
    assert match["results"] == []


def test_submit_twice_conflicts(client: TestClient, auth: dict) -> None:
    match_id = _start(client, auth)
    assert client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=auth).status_code == 202
    assert client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=auth).status_code == 409


def test_prompt_length_limits(client: TestClient, auth: dict) -> None:
    match_id = _start(client, auth)
    for prompt in ("", "x" * 2001):
        res = client.post(f"/api/matches/{match_id}/submit", json={"prompt": prompt}, headers=auth)
        assert res.status_code == 422


def test_other_users_cannot_see_or_submit(client: TestClient, auth: dict) -> None:
    match_id = _start(client, auth)
    mallory = register(client, "mallory")
    assert client.get(f"/api/matches/{match_id}", headers=mallory).status_code == 404
    res = client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=mallory)
    assert res.status_code == 404


def test_unknown_task_and_match_404(client: TestClient, auth: dict) -> None:
    assert client.get("/api/tasks/9999", headers=auth).status_code == 404
    assert client.post("/api/matches", json={"task_id": 9999}, headers=auth).status_code == 404
    assert client.get("/api/matches/9999", headers=auth).status_code == 404


def test_judging_twice_is_idempotent(
    client: TestClient, auth: dict, fake_llm: FakeLLMClient, session_factory: sessionmaker, db: Session
) -> None:
    match_id = _start(client, auth)
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "p"}, headers=auth)
    calls_after_first = len(fake_llm.calls)

    asyncio.run(judge_match(match_id, session_factory, fake_llm))

    assert len(fake_llm.calls) == calls_after_first  # match no longer 'judging' → no-op
    count = db.scalar(select(func.count()).select_from(CaseResult).where(CaseResult.match_id == match_id))
    assert count == db.scalar(select(func.count()).select_from(TaskCase).where(TaskCase.is_hidden))
