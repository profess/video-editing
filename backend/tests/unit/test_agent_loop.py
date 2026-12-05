"""Agent loop with a scripted fake LLM: success paths and every failure mode (plan §9.2)."""

import asyncio
import json
from collections.abc import Sequence
from dataclasses import dataclass, field

import pytest

from app.agent.llm import (
    FakeLLMClient,
    LLMError,
    LLMResponse,
    Message,
    ScriptStep,
    ToolCall,
    tool_call,
)
from app.agent.loop import (
    SEEING_WITH_FRAMES,
    SEEING_WITHOUT_FRAMES,
    AgentFailed,
    AgentResult,
    run_agent,
)
from app.agent.perception import PERCEPTION_TOOLS, PerceptionContext
from app.agent.tools import tool_definitions
from app.operations import REGISTRY
from tests.support.assertions import assert_timeline
from tests.support.dsl import ProjectBuilder, a, project, s
from tests.support.fakes import FakeFrames


def three_clips() -> ProjectBuilder:
    return (
        project()
        .clip("c1", asset=a("a1", s(15)))
        .clip("c2", asset=a("a2", s(20)))
        .clip("c3", asset=a("a3", s(10)))
    )


def reply(text: str = "Done.") -> LLMResponse:
    return LLMResponse(content=text)


def calls(*tool_calls: ToolCall) -> LLMResponse:
    return LLMResponse(tool_calls=list(tool_calls))


def last_tool_result(messages: Sequence[Message]) -> dict[str, object]:
    result: dict[str, object] = json.loads(messages[-1]["content"])
    return result


async def run(
    builder: ProjectBuilder, script: list[ScriptStep], **kwargs: float
) -> tuple[AgentResult, FakeLLMClient]:
    doc, ctx = builder.build()
    llm = FakeLLMClient(script)
    result = await run_agent("edit please", doc, ctx, llm, **kwargs)  # type: ignore[arg-type]
    return result, llm


async def test_single_call_success() -> None:
    result, _ = await run(
        three_clips(),
        [calls(tool_call("delete_clip", clip_id="c2", ripple=True)), reply("Removed c2.")],
    )
    assert_timeline(result.document, "[c1 0s-15s a1@0s] [c3 15s-25s a3@0s]")
    assert result.reply == "Removed c2."
    assert [op.op for op in result.applied] == ["delete_clip"]
    assert result.llm_calls == 2


async def test_multi_call_uses_id_created_by_split() -> None:
    def delete_right_half(messages: Sequence[Message]) -> LLMResponse:
        created = last_tool_result(messages)["created_ids"]
        assert isinstance(created, list)
        return calls(tool_call("delete_clip", clip_id=created[0], ripple=True))

    result, _ = await run(
        three_clips(),
        [calls(tool_call("split_clip", clip_id="c1", at_ms=10000)), delete_right_half, reply()],
    )
    assert_timeline(result.document, "[c1 0s-10s a1@0s] [c2 10s-30s a2@0s] [c3 30s-40s a3@0s]")
    assert result.applied[0].created_ids == ["n1"]


async def test_validation_error_is_returned_and_the_agent_corrects_itself() -> None:
    def check_error_then_fix(messages: Sequence[Message]) -> LLMResponse:
        error = last_tool_result(messages)
        assert error["ok"] is False
        assert error["error"]["rule"] == "outside_clip"  # type: ignore[index]
        return calls(tool_call("split_clip", clip_id="c1", at_ms=5000))

    result, _ = await run(
        three_clips(),
        [calls(tool_call("split_clip", clip_id="c1", at_ms=99000)), check_error_then_fix, reply()],
    )
    assert [op.op for op in result.applied] == ["split_clip"]


@pytest.mark.parametrize(
    "bad_call, rule",
    [
        (ToolCall(id="x", name="explode", arguments="{}"), "unknown_tool"),
        (
            ToolCall(id="x", name="delete_track", arguments='{"track_id": "video", "force": true}'),
            "agent_force_delete_not_allowed",
        ),
        (ToolCall(id="x", name="split_clip", arguments="{not json"), "invalid_arguments"),
        (ToolCall(id="x", name="split_clip", arguments="[1]"), "invalid_arguments"),
        (ToolCall(id="x", name="split_clip", arguments='{"clip_id": "c1"}'), "params_invalid"),
    ],
)
async def test_bad_tool_calls_become_tool_errors(bad_call: ToolCall, rule: str) -> None:
    seen: list[str] = []

    def record(messages: Sequence[Message]) -> LLMResponse:
        seen.append(last_tool_result(messages)["error"]["rule"])  # type: ignore[index]
        return reply("gave up")

    result, _ = await run(three_clips(), [calls(bad_call), record])
    assert seen == [rule]
    assert result.applied == []


async def test_read_only_tools_return_data_without_editing() -> None:
    def check(messages: Sequence[Message]) -> LLMResponse:
        data = last_tool_result(messages)["data"]
        assert data["duration_ms"] == 15000  # type: ignore[index]
        return reply()

    result, _ = await run(three_clips(), [calls(tool_call("get_media_info", asset_id="a1")), check])
    assert result.applied == []


async def test_unsupported_request_changes_nothing() -> None:
    builder = three_clips()
    result, _ = await run(builder, [reply("Crossfades are not supported yet.")])
    assert result.applied == []
    assert result.document == builder.document()


@dataclass
class FailureCase:
    id: str
    script: list[ScriptStep]
    code: str
    kwargs: dict[str, float] = field(default_factory=dict)


async def _slow(messages: Sequence[Message]) -> LLMResponse:  # pragma: no cover - replaced below
    raise NotImplementedError


class SlowLLM(FakeLLMClient):
    async def complete(
        self, messages: Sequence[Message], tools: Sequence[dict[str, object]]
    ) -> LLMResponse:
        await asyncio.sleep(1)
        return reply()


FAILURES = [
    FailureCase(
        "step limit", [calls(tool_call("get_project"))] * 3, "step_limit", {"max_llm_calls": 3}
    ),
    FailureCase(
        "llm error", [calls(tool_call("delete_clip", clip_id="c1")), LLMError("boom")], "llm_error"
    ),
]


@pytest.mark.parametrize("case", FAILURES, ids=lambda c: c.id)
async def test_failures_raise_agent_failed_with_attempted_operations(case: FailureCase) -> None:
    doc, ctx = three_clips().build()
    with pytest.raises(AgentFailed) as info:
        await run_agent("x", doc, ctx, FakeLLMClient(case.script), **case.kwargs)  # type: ignore[arg-type]
    assert info.value.code == case.code
    assert "operations" in info.value.details


async def test_timeout() -> None:
    doc, ctx = three_clips().build()
    with pytest.raises(AgentFailed) as info:
        await run_agent("x", doc, ctx, SlowLLM([]), timeout_s=0.05)
    assert info.value.code == "timeout"


async def test_prompt_contains_project_ids_and_assets() -> None:
    _, llm = await run(three_clips(), [reply()])
    system = llm.requests[0][0]["content"]
    assert '"clip_id": "c2"' in system and '"asset_id": "a3"' in system
    assert "[c1 0s-15s a1@0s]" in system
    assert llm.requests[0][1] == {"role": "user", "content": "edit please"}


def test_every_agent_operation_and_perception_tool_is_a_tool_with_a_flat_schema() -> None:
    tools = {t["function"]["name"]: t["function"] for t in tool_definitions(vision=True)}
    agent_ops = {name for name, spec in REGISTRY.items() if spec.agent}
    assert set(tools) == agent_ops | set(PERCEPTION_TOOLS)
    assert {"add_track", "delete_track", "update_track", "move_track"} <= tools.keys()
    for name, function in tools.items():
        text = json.dumps(function["parameters"])
        assert "$ref" not in text and "$defs" not in text, name
        assert function["description"] and "\n" not in function["description"], name


# --- the vision gate (plan 06) ---


def tool_names(*, vision: bool) -> set[str]:
    return {t["function"]["name"] for t in tool_definitions(vision=vision)}


def test_without_vision_view_frames_is_not_a_tool() -> None:
    without = tool_names(vision=False)
    assert "view_frames" not in without
    assert {"get_silences", "find_fillers", "get_transcript", "find_in_transcript"} <= without
    assert tool_names(vision=True) == without | {"view_frames"}


@pytest.mark.parametrize("vision", [False, True], ids=["text-only model", "vision model"])
async def test_the_prompt_and_tools_follow_the_frame_source(vision: bool) -> None:
    doc, ctx = three_clips().build()
    llm = FakeLLMClient([reply()])
    perception = PerceptionContext(frames=FakeFrames() if vision else None, view_calls_left=6)
    await run_agent("edit please", doc, ctx, llm, perception=perception)
    system = llm.requests[0][0]["content"]
    offered = {t["function"]["name"] for t in llm.tools_requests[0]}
    assert "{seeing}" not in system
    if vision:
        assert SEEING_WITH_FRAMES in system and "view_frames" in offered
    else:
        assert SEEING_WITHOUT_FRAMES in system and SEEING_WITH_FRAMES not in system
        assert "view_frames" not in system and "view_frames" not in offered


async def test_a_view_frames_call_without_vision_is_an_unknown_tool() -> None:
    doc, ctx = three_clips().build()
    llm = FakeLLMClient(
        [
            LLMResponse(tool_calls=[tool_call("view_frames", "v1", start_ms=0, end_ms=s(2))]),
            reply(),
        ]
    )
    result = await run_agent("look", doc, ctx, llm, perception=PerceptionContext())
    second = llm.requests[1]
    assert json.loads(second[-1]["content"])["error"]["rule"] == "unknown_tool"
    assert [m["role"] for m in second] == ["system", "user", "assistant", "tool"]
    assert result.looked_at == []
