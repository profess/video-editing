"""Task generation (plans/06): spec validation, cross-check, gate, de-duplication, the agent loop, admin API."""

import asyncio
import json
import sys
from pathlib import Path

import pytest
from fastapi.testclient import TestClient
from pydantic import ValidationError
from sqlalchemy import select
from sqlalchemy.orm import Session, sessionmaker

from app.config import settings
from app.generation import agent, pipeline, sandbox_client
from app.generation.spec import GeneratedSpec
from app.llm import FakeLLMClient, LLMResult, Role
from app.models import BotPrompt, GenerationRun, Task
from tests.conftest import register

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "sandbox"))
import runner  # noqa: E402

CODE = """
def solve(input: str) -> str:
    return str(sum(1 for ch in input.lower() if ch in "aeiou"))
"""
INPUTS = [f"word{'a' * i}{'e' * (i % 3)} sample {i}" for i in range(14)]
ANSWERS = {i: runner.run(CODE, [i])[0]["output"] for i in INPUTS}
INSTRUCTIONS = (
    "Each case is a short line of text. Output ONLY the number of vowels it contains, as digits.\n\n"
    "R1 Vowels are a, e, i, o, u in either case; y is never a vowel.\n"
    "R2 Count every occurrence, including repeats.\n"
    "R3 Output digits only: no words, no punctuation, no explanation, no code fences.\n"
    "R4 Digits inside the text are not vowels and are ignored.\n"
    "R5 An empty count is 0.\n\n"
    "Scoring is exact. Your prompt may be at most 400 characters, so decide what the model needs to be told."
)
BRONZE = "Count the vowels."
SILVER = "Count vowels (aeiou). Output only the number."
GOLD = "Count a,e,i,o,u; digits only."


def spec(**overrides) -> dict:
    return {
        "title": "Count the vowels",
        "category": "transformation",
        "difficulty": 2,
        "instructions": INSTRUCTIONS,
        "checker": "exact",
        "reference_solution": CODE,
        "inputs": INPUTS,
        "edge_case_notes": ["repeats", "digits"],
        "bronze": BRONZE,
        "silver": SILVER,
        "gold": GOLD,
    } | overrides


@pytest.fixture(autouse=True)
def local_sandbox(monkeypatch: pytest.MonkeyPatch) -> None:
    """The real runner in-process instead of the sandbox container."""

    async def run_reference(code: str, inputs: list[str]) -> list[dict]:
        try:
            return runner.run(code, inputs)
        except runner.Rejected as e:
            raise sandbox_client.SandboxError(str(e)) from e

    monkeypatch.setattr(sandbox_client, "run_reference", run_reference)


def separating_llm(silver_right: int = 3, solver_wrong: int = 0, gold_wrong: int = 0) -> FakeLLMClient:
    """Executor: gold right (except `gold_wrong` inputs), silver right on the first `silver_right` hidden inputs,
    bronze always wrong. Solver agrees with the reference except on `solver_wrong` inputs."""

    def handler(role: Role, system: str, user: str) -> str | None:
        if role == Role.SOLVER:
            case_input = user.split("Input:\n", 1)[1]
            return "999" if INPUTS.index(case_input) < solver_wrong else ANSWERS[case_input]
        if role == Role.EXECUTOR:
            index = INPUTS.index(user)
            if system == GOLD:
                return "999" if index > len(INPUTS) - 1 - gold_wrong else ANSWERS[user]
            if system == SILVER:
                return ANSWERS[user] if 1 <= index <= silver_right else "many"
            return "There are several vowels."
        return None

    return FakeLLMClient(handler=handler)


def _run(coro):
    return asyncio.run(coro)


# --- spec -----------------------------------------------------------------------------------------------------


@pytest.mark.parametrize(
    "overrides",
    [
        {"instructions": "too short to beat the budget"},
        {"gold": "x" * 401},
        {"inputs": INPUTS[:5]},
        {"inputs": [INPUTS[0]] * 14},
        {"silver": GOLD},
        {"checker": "sql_result"},  # needs a fixture the agent can't provide
        {"difficulty": 9},
    ],
)
def test_spec_validation_rejects(overrides: dict) -> None:
    with pytest.raises(ValidationError):
        GeneratedSpec(**spec(**overrides))


def test_spec_has_no_status_field() -> None:
    # The agent can't approve its own task: there is nothing to set.
    assert "status" not in GeneratedSpec.model_fields
    assert GeneratedSpec(**spec(status="valid")).model_dump().get("status") is None


# --- pipeline -------------------------------------------------------------------------------------------------


def test_cross_check_keeps_only_agreeing_cases() -> None:
    kept, counts = _run(pipeline.cross_check(separating_llm(solver_wrong=3), GeneratedSpec(**spec())))
    assert counts == {
        "inputs": 14,
        "kept": 11,
        "reference_crashed": 0,
        "reference_bad_format": 0,
        "solver_disagreed": 3,
    }
    assert all(c.expected == ANSWERS[c.input] for c in kept)


def test_crashing_reference_cases_are_dropped() -> None:
    crashy = "def solve(input: str) -> str:\n    if 'sample 1' in input:\n        raise ValueError('x')\n    return '1'"
    _, counts = _run(pipeline.cross_check(separating_llm(), GeneratedSpec(**spec(reference_solution=crashy))))
    assert counts["reference_crashed"] >= 1


def test_accepted_task_joins_the_ranked_pool(session_factory: sessionmaker, db: Session) -> None:
    verdict = _run(pipeline.evaluate_and_save(separating_llm(), session_factory, GeneratedSpec(**spec()), run_id=1))
    assert verdict.accepted, verdict.details["checks"]
    task = db.get(Task, verdict.task_id)
    assert (task.status, task.source, task.mode, task.max_prompt_chars) == ("valid", "generated", "ranked", 400)
    assert task.reference_solution == CODE and task.embedding is not None
    assert len(task.cases) == 1 + 10 and sum(not c.is_hidden for c in task.cases) == 1
    prompts = set(db.scalars(select(BotPrompt.prompt_text).where(BotPrompt.task_id == task.id)))
    assert prompts == {BRONZE, SILVER, GOLD}
    assert verdict.details["tiers"] == {"bronze": 0.0, "silver": 0.3, "gold": 1.0}


def test_too_many_disagreements_is_rejected(session_factory: sessionmaker) -> None:
    verdict = _run(
        pipeline.evaluate_and_save(separating_llm(solver_wrong=6), session_factory, GeneratedSpec(**spec()), 1)
    )
    assert not verdict.accepted and verdict.reason.startswith("too_many_disagreements")
    assert verdict.task_id is None


def test_task_where_silver_ties_gold_is_saved_as_rejected(session_factory: sessionmaker, db: Session) -> None:
    verdict = _run(
        pipeline.evaluate_and_save(separating_llm(silver_right=10), session_factory, GeneratedSpec(**spec()), 1)
    )
    assert not verdict.accepted and "tiers" in verdict.reason
    task = db.get(Task, verdict.task_id)
    assert task.status == "rejected" and "tiers" in task.reject_reason
    assert db.scalars(select(BotPrompt).where(BotPrompt.task_id == task.id)).all() == []


def test_near_duplicate_of_an_existing_task_is_rejected(session_factory: sessionmaker) -> None:
    llm = separating_llm()
    first = _run(pipeline.evaluate_and_save(llm, session_factory, GeneratedSpec(**spec()), 1))
    again = _run(pipeline.evaluate_and_save(llm, session_factory, GeneratedSpec(**spec(title="Count the vowels!")), 2))
    assert first.accepted and not again.accepted and "not_duplicate" in again.reason


def test_rejected_or_generated_answer_keys_never_leak(client: TestClient, session_factory: sessionmaker) -> None:
    verdict = _run(pipeline.evaluate_and_save(separating_llm(), session_factory, GeneratedSpec(**spec()), 1))
    headers = register(client)
    body = client.get(f"/api/tasks/{verdict.task_id}", headers=headers).text
    assert "def solve" not in body and GOLD not in body


# --- agent loop -----------------------------------------------------------------------------------------------


def _call(name: str, args: dict, i: int = 0) -> LLMResult:
    return LLMResult(
        text=None,
        error=None,
        model="fake",
        latency_ms=1,
        tool_calls=[{"id": f"c{i}", "name": name, "arguments": json.dumps(args)}],
    )


def test_agent_uses_tools_fixes_an_invalid_spec_and_submits(session_factory: sessionmaker, db: Session) -> None:
    llm = separating_llm()
    llm.script = [
        _call("get_pool_stats", {}, 1),
        _call("run_reference", {"code": CODE, "inputs": INPUTS[:3]}, 2),
        _call("test_prompt", {"prompt": GOLD, "reference_solution": CODE, "inputs": INPUTS[:3], "checker": "exact"}, 3),
        _call("submit_task", spec(instructions="short"), 4),  # invalid: returned to the agent, not final
        _call("submit_task", spec(), 5),
    ]
    run_id = _run(agent.generate_one(llm, session_factory))
    run = db.get(GenerationRun, run_id)
    assert run.outcome == "accepted" and run.tool_calls == 5 and run.task_id is not None
    assert run.details["tools"] == ["get_pool_stats", "run_reference", "test_prompt", "submit_task", "submit_task"]
    # The tool results the agent saw: the invalid spec came back as problems to fix.
    agent_turns = [c for c in llm.calls if c["role"] == Role.GENERATOR]
    tool_msgs = [m for m in agent_turns[-1]["messages"] if m["role"] == "tool"]
    assert '"invalid spec"' in tool_msgs[3]["content"]
    assert json.loads(tool_msgs[2]["content"])["mean"] == 1.0


def test_agent_cannot_reach_anything_but_its_tools(session_factory: sessionmaker) -> None:
    tools = agent.Tools(separating_llm(), session_factory, run_id=1)
    for name in ("dispatch", "__init__", "evaluate_and_save", "verdict"):
        assert _run(tools.dispatch(name, "{}")) == {"error": f"unknown tool {name}"}
    assert _run(tools.dispatch("get_pool_stats", "not json")) == {"error": "arguments must be a JSON object"}
    assert "bad arguments" in _run(tools.dispatch("run_reference", "{}"))["error"]


def test_budget_exhaustion_and_silence_are_errors(
    session_factory: sessionmaker, db: Session, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setattr(settings, "generation_max_tool_calls", 2)
    llm = separating_llm()
    llm.script = [_call("get_pool_stats", {}, i) for i in range(5)]
    run = db.get(GenerationRun, _run(agent.generate_one(llm, session_factory)))
    assert (run.outcome, run.tool_calls) == ("error", 2) and "budget" in run.reason

    quiet = separating_llm()  # no script: the fake replies with text and never calls a tool
    run = db.get(GenerationRun, _run(agent.generate_one(quiet, session_factory)))
    assert run.outcome == "error" and "without submitting" in run.reason
    nudges = [m for m in quiet.calls[-1]["messages"] if m["role"] == "user" and "tool calls left" in m["content"]]
    assert len(nudges) == 2  # nudged twice before giving up


def test_invalid_spec_problems_are_kept_for_diagnosis(session_factory: sessionmaker, db: Session) -> None:
    llm = separating_llm()
    llm.script = [_call("submit_task", spec(instructions="short"), 1)]  # then text: gives up after the nudges
    run = db.get(GenerationRun, _run(agent.generate_one(llm, session_factory)))
    assert run.outcome == "error" and any("instructions" in p for p in run.details["last_spec_problems"])


def test_admin_can_start_and_list_runs(client: TestClient, fake_llm: FakeLLMClient) -> None:
    admin = register(client, "boss")
    settings.admin_usernames = "boss"
    try:
        assert client.post("/api/admin/generate?count=1", headers=admin).status_code == 202
        runs = client.get("/api/admin/generation-runs", headers=admin).json()
        assert client.post("/api/admin/generate?count=9", headers=admin).status_code == 422
    finally:
        settings.admin_usernames = ""
    assert isinstance(runs, list)
    assert client.post("/api/admin/generate", headers=register(client, "mallory")).status_code == 404
