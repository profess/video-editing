"""Plan mode without a database (plan 09 §4.1, §4.4): the prompt's {mode_rules}, the proposal
result and its size cap, and the Revise prompt builder."""

import json
from pathlib import Path
from typing import Any

import pytest

from app.agent import loop
from app.agent.llm import FakeLLMClient, LLMResponse, tool_call
from app.agent.loop import PLAN_RULE, PROMPT_PATH, AgentMode, run_agent, system_prompt
from app.agent.perception import PerceptionContext
from app.agent.results import PROPOSAL_FORMAT, ProposalAgentResult
from app.agent.revise_context import STALE_NOTE, build_revise_prompt
from app.jobs import handlers
from app.jobs.runner import JobFailed
from tests.support.assertions import assert_timeline
from tests.support.dsl import a, project, s

# --- {mode_rules} --------------------------------------------------------------------------


@pytest.mark.parametrize(
    "mode, has_plan_rule", [("apply", False), ("propose", True)], ids=["apply", "propose"]
)
def test_mode_rules_placeholder(mode: AgentMode, has_plan_rule: bool) -> None:
    doc, ctx = project().clip("c1", asset=a("a1", s(10))).build()
    prompt = system_prompt(doc, ctx, PerceptionContext(), mode)
    assert "{mode_rules}" not in prompt
    assert (PLAN_RULE in prompt) is has_plan_rule


def test_apply_mode_prompt_changes_only_by_whitespace(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    doc, ctx = project().clip("c1", asset=a("a1", s(10))).build()
    with_rules = system_prompt(doc, ctx, PerceptionContext(), "apply")
    without = tmp_path / "prompt.md"
    without.write_text(PROMPT_PATH.read_text(encoding="utf-8").replace("{mode_rules}", ""))
    monkeypatch.setattr(loop, "PROMPT_PATH", without)
    before_plan_mode = system_prompt(doc, ctx, PerceptionContext(), "apply")
    assert with_rules.split() == before_plan_mode.split()


async def test_project_text_cannot_inject_mode_rules() -> None:
    doc, ctx = project().text("t1", "{mode_rules}", at=s(0), dur=s(2)).build()
    prompt = system_prompt(doc, ctx, PerceptionContext(), "propose")
    assert prompt.count(PLAN_RULE) == 1
    assert '"{mode_rules}"' in prompt  # the project's text stays as written


async def test_run_agent_passes_the_mode_to_the_prompt() -> None:
    doc, ctx = project().clip("c1", asset=a("a1", s(10))).build()
    llm = FakeLLMClient([LLMResponse(content="1. Nothing to do.")])
    await run_agent("x", doc, ctx, llm, mode="propose")
    assert PLAN_RULE in llm.requests[0][0]["content"]


# --- proposal results ----------------------------------------------------------------------


async def test_proposal_result_keeps_both_documents_and_has_no_version() -> None:
    doc, ctx = project().clip("c1", asset=a("a1", s(10))).build()
    llm = FakeLLMClient(
        [
            LLMResponse(tool_calls=[tool_call("split_clip", clip_id="c1", at_ms=4000)]),
            LLMResponse(content="1. Split at 0:04."),
        ]
    )
    result = await run_agent("split", doc, ctx, llm, mode="propose")
    out = handlers.proposal_result(result, doc, base_version=7).model_dump(mode="json")

    assert out["kind"] == "proposal"
    assert "version" not in out
    assert out["applied_version"] is None
    proposal = out["proposal"]
    assert (proposal["format"], proposal["base_version"]) == (PROPOSAL_FORMAT, 7)
    assert [(o["op"], o["created_ids"]) for o in proposal["operations"]] == [("split_clip", ["n1"])]
    parsed = ProposalAgentResult.model_validate(out).proposal
    assert parsed is not None
    assert_timeline(parsed.document_before, "[c1 0s-10s a1@0s]")
    assert_timeline(parsed.document_after, "[c1 0s-4s a1@0s] [n1 4s-10s a1@4s]")


async def test_proposal_is_null_when_the_agent_made_no_edits() -> None:
    doc, ctx = project().clip("c1", asset=a("a1", s(10))).build()
    llm = FakeLLMClient([LLMResponse(content="Crossfades are not supported yet.")])
    result = await run_agent("crossfade", doc, ctx, llm, mode="propose")
    out = handlers.proposal_result(result, doc, base_version=2)
    assert (out.proposal, out.reply) == (None, "Crossfades are not supported yet.")


async def test_oversized_proposal_fails_with_proposal_too_large(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setattr(handlers, "MAX_PROPOSAL_BYTES", 500)
    doc, ctx = project().clip("c1", asset=a("a1", s(10))).build()
    llm = FakeLLMClient(
        [
            LLMResponse(tool_calls=[tool_call("split_clip", clip_id="c1", at_ms=4000)]),
            LLMResponse(content="Split."),
        ]
    )
    result = await run_agent("split", doc, ctx, llm, mode="propose")
    with pytest.raises(JobFailed) as failed:
        handlers.proposal_result(result, doc, base_version=2)
    assert failed.value.code == "proposal_too_large"


# --- Revise prompt -------------------------------------------------------------------------


def ops(count: int) -> list[dict[str, Any]]:
    return [
        {"op": "split_clip", "params": {"clip_id": "c1", "at_ms": i}, "created_ids": []}
        for i in range(count)
    ]


@pytest.mark.parametrize(
    "reply, operations, stale, contains, excludes",
    [
        (
            "Cut 3 silences.",
            ops(1),
            False,
            ["Original request:\nCut the silences", "Cut 3 silences.", 'split_clip {"at_ms":0,'],
            [STALE_NOTE],
        ),
        ("x", ops(1), True, [STALE_NOTE], []),
        ("x", [], False, ["Your previous operations:\n(none)"], []),
        ("x", ops(50), False, ['"at_ms":49,'], ["more"]),
        ("x", ops(53), False, ['"at_ms":49,', "…and 3 more"], ['"at_ms":50,']),
        ("r" * 4000, ops(1), False, ["r" * 4000 + "\n"], ["r" * 4001]),
        ("r" * 4001, ops(1), False, ["r" * 4000 + "…"], ["r" * 4001]),
    ],
    ids=[
        "basic",
        "stale-note",
        "no-operations",
        "50-ops-all-listed",
        "op-cap",
        "reply-at-limit",
        "reply-truncated",
    ],
)
def test_build_revise_prompt(
    reply: str,
    operations: list[dict[str, Any]],
    stale: bool,
    contains: list[str],
    excludes: list[str],
) -> None:
    feedback = ["keep the long pause"]
    prompt = build_revise_prompt("Cut the silences", feedback, reply, operations, stale)
    for text in contains:
        assert text in prompt
    for text in excludes:
        assert text not in prompt


def test_revise_prompt_lists_feedback_oldest_first() -> None:
    prompt = build_revise_prompt("Cut the silences", ["first", "second", "third"], "x", [], False)
    assert prompt.endswith("1. first\n2. second\n3. third")


def test_revise_prompt_operation_lines_are_compact_json() -> None:
    operation = {"op": "remove_ranges", "params": {"ranges": [{"start_ms": 1, "end_ms": 2}]}}
    prompt = build_revise_prompt("x", ["y"], "z", [operation], False)
    params = json.dumps(operation["params"], separators=(",", ":"), sort_keys=True)
    assert f"- remove_ranges {params}" in prompt
