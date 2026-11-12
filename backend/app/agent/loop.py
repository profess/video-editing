"""The agent loop (plan §6.1): an LLM plans tool calls; we validate and apply them in memory.

Pure with respect to storage: no database, no files. The caller saves the result.
"""

import asyncio
import json
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from app.agent.llm import LLMClient, LLMError, Message, ToolCall
from app.agent.tools import tool_definitions
from app.domain.document import ProjectDocument
from app.operations import EditContext, OperationError, apply_operation, run_read_tool
from app.operations.read_tools import asset_view, project_view
from app.operations.registry import REGISTRY, parse_params
from app.services.edits import AppliedOperation

PROMPT_PATH = Path(__file__).parent / "prompts" / "system_v1.md"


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


def system_prompt(doc: ProjectDocument, ctx: EditContext) -> str:
    template = PROMPT_PATH.read_text(encoding="utf-8")
    return template.replace("{project}", json.dumps(project_view(doc), indent=1)).replace(
        "{assets}", json.dumps([asset_view(a) for a in ctx.assets.values()], indent=1)
    )


class _Session:
    """State of one agent run: the working document and the edits applied so far."""

    def __init__(self, doc: ProjectDocument, ctx: EditContext):
        self.doc = doc
        self.ctx = ctx
        self.applied: list[AppliedOperation] = []

    def execute(self, call: ToolCall) -> dict[str, Any]:
        spec = REGISTRY.get(call.name)
        if spec is None:
            return _error(call.name, "unknown_tool", f"there is no tool named {call.name!r}")
        try:
            arguments = json.loads(call.arguments or "{}")
        except json.JSONDecodeError as err:
            return _error(call.name, "invalid_arguments", f"arguments are not valid JSON: {err}")
        if not isinstance(arguments, dict):
            return _error(call.name, "invalid_arguments", "arguments must be a JSON object")
        try:
            if not spec.mutates:
                return {"ok": True, "data": run_read_tool(self.doc, call.name, arguments, self.ctx)}
            params = parse_params(spec, arguments)
            result = apply_operation(self.doc, call.name, params, self.ctx)
        except OperationError as err:
            return {"ok": False, "error": err.to_dict()}
        self.doc = result.document
        self.applied.append(
            AppliedOperation(call.name, params.model_dump(mode="json"), result.created_ids)
        )
        return {"ok": True, "created_ids": result.created_ids, "project": project_view(self.doc)}

    def details(self, last_message: str | None = None) -> dict[str, Any]:
        return {"operations": [a.to_dict() for a in self.applied], "last_message": last_message}


def _error(tool: str, rule: str, message: str) -> dict[str, Any]:
    return {"ok": False, "error": {"op": tool, "rule": rule, "field": None, "message": message}}


async def run_agent(
    prompt: str,
    doc: ProjectDocument,
    ctx: EditContext,
    llm: LLMClient,
    *,
    max_llm_calls: int = 10,
    timeout_s: float = 180.0,
) -> AgentResult:
    """Run the agent to completion. All or nothing: raises AgentFailed on any abnormal end."""
    session = _Session(doc, ctx)
    tools = tool_definitions()
    messages: list[Message] = [
        {"role": "system", "content": system_prompt(doc, ctx)},
        {"role": "user", "content": prompt},
    ]
    last_message: str | None = None
    calls = 0
    try:
        async with asyncio.timeout(timeout_s):
            while calls < max_llm_calls:
                calls += 1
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
                    )
                messages.append(response.as_message())
                for call in response.tool_calls:
                    result = session.execute(call)
                    messages.append(
                        {"role": "tool", "tool_call_id": call.id, "content": json.dumps(result)}
                    )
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
