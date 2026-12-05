"""The agent loop (plan 01 §6.1, plan 03 §4.7): an LLM plans tool calls; we validate and apply
edits in memory, and answer perception tools (transcript, frames) from the footage index.

No database. The caller saves the result. Frame grabs go through `PerceptionContext.frames`.
"""

import asyncio
import base64
import json
from dataclasses import dataclass, field, replace
from pathlib import Path
from typing import Any, Literal

from app.agent.footage_log import format_footage_log
from app.agent.llm import LLMClient, LLMError, Message, ToolCall
from app.agent.perception import PERCEPTION_TOOLS, PerceptionContext, run_perception_tool
from app.agent.tools import tool_definitions
from app.domain.document import ProjectDocument
from app.domain.footage import map_to_timeline
from app.operations import EditContext, OperationError, apply_operation, run_read_tool
from app.operations.read_tools import asset_view, project_view
from app.operations.registry import REGISTRY, parse_params
from app.services.edits import AppliedOperation

PROMPT_PATH = Path(__file__).parent / "prompts" / "system_v2.md"
KEEP_IMAGE_MESSAGES = 2
"""Only the most recent view_frames image batches stay in the conversation."""
OMITTED_FRAMES = "[frames from an earlier view_frames call omitted]"

SEEING_WITH_FRAMES = (
    "- For anything visual, find the candidate SHOT in the log, then call view_frames on it. "
    "Narrow the range with more view_frames calls until neighbouring frames are at most 500 ms "
    "apart before you cut on a visual event.\n"
    "- view_frames shows the source video only, without the project's text overlays."
)
SEEING_WITHOUT_FRAMES = (
    "- You cannot look at frames. For visual requests, use the SHOT captions; if they are not "
    "specific enough, make your best guess and say exactly what you assumed."
)
"""The two variants of the prompt's {seeing} placeholder (plan 06 §4.1)."""

AgentMode = Literal["apply", "propose"]
PLAN_RULE = "- Begin your reply with a short numbered plan of what you did, then your assumptions."
MODE_RULES: dict[AgentMode, str] = {"apply": "", "propose": PLAN_RULE}
"""The prompt's {mode_rules} placeholder (plan 09 §4.1): Plan mode asks for a numbered plan."""


class AgentFailed(Exception):
    def __init__(self, code: str, message: str, details: dict[str, Any] | None = None):
        super().__init__(message)
        self.code = code
        self.message = message
        self.details = details or {}


@dataclass
class AgentResult:
    reply: str
    document: ProjectDocument
    applied: list[AppliedOperation] = field(default_factory=list)
    llm_calls: int = 0
    looked_at: list[dict[str, Any]] = field(default_factory=list)
    """Perception calls made (tool name and arguments), for evaluation and debugging."""


def system_prompt(
    doc: ProjectDocument,
    ctx: EditContext,
    perception: PerceptionContext,
    mode: AgentMode = "apply",
) -> str:
    template = PROMPT_PATH.read_text(encoding="utf-8")
    footage = format_footage_log(map_to_timeline(doc, perception.indexes))
    seeing = SEEING_WITH_FRAMES if perception.frames is not None else SEEING_WITHOUT_FRAMES
    # Fixed texts ({seeing}, {mode_rules}) first, data last: project, asset, and footage text
    # (user-controlled names, transcripts) can then never inject a placeholder.
    return (
        template.replace("{seeing}", seeing)
        .replace("{mode_rules}", MODE_RULES[mode])
        .replace("{project}", json.dumps(project_view(doc), indent=1))
        .replace("{assets}", json.dumps([asset_view(a) for a in ctx.assets.values()], indent=1))
        .replace("{footage}", footage)
    )


@dataclass
class _ToolOutcome:
    result: dict[str, Any]
    images: list[tuple[str, bytes]] = field(default_factory=list)


class _Session:
    """State of one agent run: the working document and the edits applied so far."""

    def __init__(self, doc: ProjectDocument, ctx: EditContext, perception: PerceptionContext):
        self.doc = doc
        self.ctx = ctx
        self.perception = perception
        self.vision = perception.frames is not None
        self.applied: list[AppliedOperation] = []
        self.looked_at: list[dict[str, Any]] = []

    async def execute(self, call: ToolCall) -> _ToolOutcome:
        known = (call.name in REGISTRY and REGISTRY[call.name].agent) or (
            call.name in PERCEPTION_TOOLS
            and (self.vision or not PERCEPTION_TOOLS[call.name].needs_vision)
        )
        if not known:
            return _ToolOutcome(_error(call.name, "unknown_tool", f"no tool named {call.name!r}"))
        try:
            arguments = json.loads(call.arguments or "{}")
        except json.JSONDecodeError as err:
            return _ToolOutcome(
                _error(call.name, "invalid_arguments", f"arguments are not valid JSON: {err}")
            )
        if not isinstance(arguments, dict):
            return _ToolOutcome(
                _error(call.name, "invalid_arguments", "arguments must be a JSON object")
            )
        try:
            if call.name in PERCEPTION_TOOLS:
                self.looked_at.append({"tool": call.name, "args": arguments})
                seen = await run_perception_tool(self.doc, call.name, arguments, self.perception)
                return _ToolOutcome({"ok": True, "data": seen.data}, seen.images)
            spec = REGISTRY[call.name]
            if not spec.mutates:
                return _ToolOutcome(
                    {"ok": True, "data": run_read_tool(self.doc, call.name, arguments, self.ctx)}
                )
            params = parse_params(spec, arguments)
            result = apply_operation(self.doc, call.name, params, self.ctx)
        except OperationError as err:
            return _ToolOutcome({"ok": False, "error": err.to_dict()})
        self.doc = result.document
        self.applied.append(
            AppliedOperation(call.name, params.model_dump(mode="json"), result.created_ids)
        )
        return _ToolOutcome(
            {"ok": True, "created_ids": result.created_ids, "project": project_view(self.doc)}
        )

    def details(self, last_message: str | None = None) -> dict[str, Any]:
        return {
            "operations": [a.to_dict() for a in self.applied],
            "last_message": last_message,
            "looked_at": self.looked_at,
        }


def _error(tool: str, rule: str, message: str) -> dict[str, Any]:
    return {"ok": False, "error": {"op": tool, "rule": rule, "field": None, "message": message}}


def image_message(call_ids: list[str], images: list[tuple[str, bytes]]) -> Message:
    """One user message carrying the frames of this turn's view_frames calls, each labeled."""
    parts: list[dict[str, Any]] = [
        {"type": "text", "text": f"Frames requested by view_frames (call {', '.join(call_ids)}):"}
    ]
    for label, jpeg in images:
        parts.append({"type": "text", "text": label})
        url = "data:image/jpeg;base64," + base64.b64encode(jpeg).decode()
        parts.append({"type": "image_url", "image_url": {"url": url}})
    return {"role": "user", "content": parts}


def prune_images(messages: list[Message], image_indexes: list[int]) -> None:
    """Replace all but the newest KEEP_IMAGE_MESSAGES image messages with a short note."""
    for index in image_indexes[:-KEEP_IMAGE_MESSAGES]:
        messages[index] = {"role": "user", "content": OMITTED_FRAMES}


async def run_agent(
    prompt: str,
    doc: ProjectDocument,
    ctx: EditContext,
    llm: LLMClient,
    *,
    perception: PerceptionContext | None = None,
    max_llm_calls: int = 16,
    timeout_s: float = 300.0,
    mode: AgentMode = "apply",
) -> AgentResult:
    """Run the agent to completion. All or nothing: raises AgentFailed on any abnormal end.

    `mode` only changes the prompt (Plan mode asks for a numbered plan); either way the edits
    stay in memory and the caller decides whether to save them."""
    perception = perception or PerceptionContext()
    session = _Session(doc, replace(ctx, actor="agent"), perception)
    tools = tool_definitions(vision=session.vision)
    messages: list[Message] = [
        {"role": "system", "content": system_prompt(doc, ctx, perception, mode)},
        {"role": "user", "content": prompt},
    ]
    image_indexes: list[int] = []
    last_message: str | None = None
    calls = 0
    try:
        async with asyncio.timeout(timeout_s):
            while calls < max_llm_calls:
                calls += 1
                prune_images(messages, image_indexes)
                try:
                    response = await llm.complete(messages, tools)
                except LLMError as err:
                    raise AgentFailed("llm_error", str(err), session.details(last_message)) from err
                last_message = response.content
                if not response.tool_calls:
                    return AgentResult(
                        reply=(response.content or "").strip() or "Done.",
                        document=session.doc,
                        applied=session.applied,
                        llm_calls=calls,
                        looked_at=session.looked_at,
                    )
                messages.append(response.as_message())
                images: list[tuple[str, bytes]] = []
                image_calls: list[str] = []
                for call in response.tool_calls:
                    outcome = await session.execute(call)
                    messages.append(
                        {
                            "role": "tool",
                            "tool_call_id": call.id,
                            "content": json.dumps(outcome.result),
                        }
                    )
                    if outcome.images:
                        images += outcome.images
                        image_calls.append(call.id)
                if images:  # tool messages can't carry images, so they follow as a user message
                    image_indexes.append(len(messages))
                    messages.append(image_message(image_calls, images))
    except TimeoutError as err:
        raise AgentFailed(
            "timeout",
            f"the agent did not finish within {timeout_s:g} s",
            session.details(last_message),
        ) from err
    raise AgentFailed(
        "step_limit",
        f"the agent did not finish within {max_llm_calls} model calls",
        session.details(last_message),
    )
