import asyncio

from fastapi.testclient import TestClient
from sqlalchemy import func, select
from sqlalchemy.orm import Session, sessionmaker

from app.judging import judge_match
from app.llm import FakeLLMClient
from app.models import CaseResult
from app.task_bank import address
from tests.conftest import register

TASK = address.TASK
HIDDEN = [(c.input, c.expected) for c in TASK.hidden]


def _task_id(client: TestClient, auth: dict, title: str = TASK.title) -> int:
    return next(t["id"] for t in client.get("/api/tasks", headers=auth).json() if t["title"] == title)


def _start(client: TestClient, auth: dict, title: str = TASK.title) -> int:
    res = client.post("/api/matches", json={"task_id": _task_id(client, auth, title)}, headers=auth)
    assert res.status_code == 201
    return res.json()["id"]


def test_task_detail_never_exposes_hidden_cases(client: TestClient, auth: dict) -> None:
    res = client.get(f"/api/tasks/{_task_id(client, auth)}", headers=auth)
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


def test_ranked_tasks_enforce_their_prompt_budget(client: TestClient, auth: dict) -> None:
    # The budget is below the instructions' length, so pasting them is rejected (plans/00 D13).
    detail = client.get(f"/api/tasks/{_task_id(client, auth)}", headers=auth).json()
    assert detail["max_prompt_chars"] == TASK.max_prompt_chars < len(detail["instructions"])
    match_id = _start(client, auth)
    res = client.post(f"/api/matches/{match_id}/submit", json={"prompt": detail["instructions"]}, headers=auth)
    assert res.status_code == 422
    assert "400-character" in res.json()["detail"]
    ok = client.post(f"/api/matches/{match_id}/submit", json={"prompt": "x" * TASK.max_prompt_chars}, headers=auth)
    assert ok.status_code == 202


def test_creative_tasks_keep_the_global_limit(client: TestClient, auth: dict) -> None:
    creative = next(t for t in client.get("/api/tasks", headers=auth).json() if t["mode"] == "creative")
    assert client.get(f"/api/tasks/{creative['id']}", headers=auth).json()["max_prompt_chars"] == 2000


def test_only_tasks_that_passed_the_gate_are_listed(client: TestClient, auth: dict) -> None:
    from app.task_bank import TASKS

    titles = {t["title"] for t in client.get("/api/tasks", headers=auth).json() if t["mode"] == "ranked"}
    assert titles == {t.title for t in TASKS if t.status == "valid"}
    assert "Invoice → JSON" not in titles  # the retired M2 task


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
    assert count == len(HIDDEN)


def test_seed_is_idempotent_and_syncs_tasks(session_factory) -> None:
    from app.models import Task, TaskCase
    from app.seed import CREATIVE_TASKS, seed
    from app.task_bank import TASKS

    with session_factory() as db:
        task = db.query(Task).filter_by(slug=CREATIVE_TASKS[0]["slug"]).one()
        task.baseline_prompt = "stale"
        ranked = db.query(Task).filter_by(slug=TASK.slug).one()
        ranked.instructions = "stale"
        db.query(TaskCase).filter_by(task_id=ranked.id, position=3).one().expected = "stale"
        db.commit()
        seed(db)
        seed(db)
        assert db.query(Task).count() == len(TASKS) + len(CREATIVE_TASKS)
        assert db.query(TaskCase).filter_by(task_id=ranked.id).count() == 1 + len(TASK.hidden)
        db.refresh(task)
        db.refresh(ranked)
        assert task.baseline_prompt == CREATIVE_TASKS[0]["baseline_prompt"]
        assert ranked.instructions == TASK.instructions
        case = db.query(TaskCase).filter_by(task_id=ranked.id, position=3).one()
        assert case.expected == TASK.hidden[2].expected


def test_seed_retires_the_m2_invoice_task(session_factory) -> None:
    from app.models import Task
    from app.seed import seed

    with session_factory() as db:
        db.add(Task(slug="invoice-json", title="Invoice → JSON", category="extraction", instructions="old"))
        db.commit()
        seed(db)
        assert db.query(Task).filter_by(slug="invoice-json").one().status == "retired"
