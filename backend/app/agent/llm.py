"""LLM client interface, the NRP implementation, and a scripted fake for tests (plan §6.4)."""

import copy
import logging
from collections.abc import Callable, Sequence
from dataclasses import dataclass, field
from typing import Any, Protocol

import openai

log = logging.getLogger(__name__)

Message = dict[str, Any]
ToolDef = dict[str, Any]


class LLMError(Exception):
    """The model could not be reached or returned an unusable response."""


@dataclass
class ToolCall:
    id: str
    name: str
    arguments: str  # JSON text, exactly as the model produced it


@dataclass
class LLMResponse:
    content: str | None = None
    tool_calls: list[ToolCall] = field(default_factory=list)

    def as_message(self) -> Message:
        message: Message = {"role": "assistant", "content": self.content or ""}
        if self.tool_calls:
            message["tool_calls"] = [
                {
                    "id": c.id,
                    "type": "function",
                    "function": {"name": c.name, "arguments": c.arguments},
                }
                for c in self.tool_calls
            ]
        return message


class LLMClient(Protocol):
    async def complete(
        self, messages: Sequence[Message], tools: Sequence[ToolDef] = ()
    ) -> LLMResponse:
        """One chat completion. With no tools, the request carries no tool fields at all."""
        ...


class NRPClient:
    """OpenAI-compatible chat completions against NRP's managed LLMs."""

    def __init__(self, base_url: str, api_key: str, model: str, timeout_s: float = 90.0):
        self.model = model
        self._client = openai.AsyncOpenAI(
            base_url=base_url, api_key=api_key or "missing", timeout=timeout_s, max_retries=2
        )

    async def complete(
        self, messages: Sequence[Message], tools: Sequence[ToolDef] = ()
    ) -> LLMResponse:
        request: dict[str, Any] = {
            "model": self.model,
            "messages": list(messages),
            "temperature": 0,
        }
        if tools:  # a request without tools must not carry tool fields at all
            request |= {"tools": list(tools), "tool_choice": "auto"}
        try:
            response: Any = await self._client.chat.completions.create(**request)
        except openai.OpenAIError as err:
            raise LLMError(f"{type(err).__name__}: {err}") from err
        if not response.choices:
            raise LLMError("model returned no choices")
        message = response.choices[0].message
        calls = [
            ToolCall(id=c.id, name=c.function.name, arguments=c.function.arguments or "{}")
            for c in (message.tool_calls or [])
            if getattr(c, "function", None) is not None
        ]
        log.debug("llm %s -> content=%r tool_calls=%s", self.model, message.content, calls)
        return LLMResponse(content=message.content, tool_calls=calls)


ScriptStep = LLMResponse | Exception | Callable[[Sequence[Message]], LLMResponse]


class FakeLLMClient:
    """Plays back a script of responses. Records every request for assertions.
    When the script is exhausted, `fallback` (if given) answers every further request."""

    def __init__(self, script: Sequence[ScriptStep], fallback: ScriptStep | None = None):
        self.script = list(script)
        self.fallback = fallback
        self.requests: list[list[Message]] = []
        self.tools_requests: list[list[ToolDef]] = []

    async def complete(
        self, messages: Sequence[Message], tools: Sequence[ToolDef] = ()
    ) -> LLMResponse:
        self.requests.append(copy.deepcopy(list(messages)))
        self.tools_requests.append(list(tools))
        if not self.script and self.fallback is None:
            raise LLMError("fake LLM script exhausted")
        step = self.script.pop(0) if self.script else self.fallback
        assert step is not None
        if isinstance(step, Exception):
            raise step
        if callable(step):
            return step(messages)
        return step


def tool_call(name: str, call_id: str | None = None, **arguments: Any) -> ToolCall:
    """Test helper: a tool call with JSON arguments."""
    import json

    return ToolCall(id=call_id or f"call_{name}", name=name, arguments=json.dumps(arguments))
