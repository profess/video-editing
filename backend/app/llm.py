"""NRP LLM client wrapper (plans/04).

Callers pick a role and a frozen settings snapshot, never ad-hoc params, so every player's
prompt runs under identical settings. Failures come back as LLMResult.error — never raised —
so judging can turn them into per-case errors.
"""

import asyncio
import collections
import contextvars
import enum
import json
import random
import re
import time
import zlib
from collections.abc import Callable
from dataclasses import dataclass
from typing import Protocol

import openai

from app.config import settings


class Role(enum.StrEnum):
    EXECUTOR = "executor"
    JUDGE = "judge"
    CLASSIFIER = "classifier"
    # Task generation (plans/06): the agent, its independent cross-check solver, and duplicate-detection embeddings.
    GENERATOR = "generator"
    SOLVER = "solver"
    EMBED = "embed"


# Which match or generation run a call belongs to, for the llm_calls log (plans/04). A ContextVar so it follows
# the asyncio tasks a judge or generator run spawns without being threaded through every signature.
call_context: contextvars.ContextVar[dict | None] = contextvars.ContextVar("llm_call_context", default=None)
# Calls waiting to be written to llm_calls by the background loop. deque.append is thread-safe.
CALL_LOG: collections.deque[dict] = collections.deque(maxlen=10_000)


def record_call(role: Role, model: str, latency_ms: int, input_tokens, output_tokens, error: str | None) -> None:
    CALL_LOG.append(
        {
            "role": str(role),
            "model": model,
            "latency_ms": latency_ms,
            "input_tokens": input_tokens,
            "output_tokens": output_tokens,
            "error": error,
            **(call_context.get() or {}),
        }
    )


@dataclass
class LLMResult:
    text: str | None
    error: str | None
    model: str
    latency_ms: int
    input_tokens: int | None = None
    output_tokens: int | None = None
    # Tool-calling turns (generator agent): [{"id", "name", "arguments": <json string>}].
    tool_calls: list[dict] | None = None


class LLMClient(Protocol):
    async def chat(self, role: Role, system: str, user: str, call_settings: dict) -> LLMResult: ...

    async def complete(
        self, role: Role, messages: list[dict], call_settings: dict, tools: list[dict] | None = None
    ) -> LLMResult: ...

    async def embed(self, texts: list[str]) -> list[list[float]] | None: ...


def executor_settings() -> dict:
    """Snapshot stored on each match; judging reads settings from the match, not from config."""
    return {
        "model": settings.llm_executor_model,
        "max_tokens": settings.llm_executor_max_tokens,
        "temperature": 0,
        "seed": settings.llm_executor_seed,
        # Reasoning must be off: with it on, qwen3-small spends the whole token budget thinking.
        "enable_thinking": False,
    }


def judge_settings() -> dict:
    return {
        "model": settings.llm_judge_model,
        "max_tokens": 1500,
        "temperature": 0,
        "seed": settings.llm_executor_seed,
        "reasoning_effort": settings.llm_judge_reasoning_effort,
        "json": True,
    }


def classifier_settings() -> dict:
    return {
        "model": settings.llm_classifier_model,
        "max_tokens": 200,
        "temperature": 0,
        "seed": settings.llm_executor_seed,
        "enable_thinking": False,
        "json": True,
    }


def generator_settings() -> dict:
    """The task-generation agent (plans/06): a different model family from the executor, so the cross-check
    is more independent (D4). Low reasoning effort keeps agent turns fast."""
    return {
        "model": settings.llm_generator_model,
        "max_tokens": 8192,
        "temperature": 0.7,
        "seed": settings.llm_executor_seed,
        "reasoning_effort": "low",
    }


def solver_settings() -> dict:
    """Independent solver for the cross-check: sees only instructions + one input, never the reference code."""
    return {
        "model": settings.llm_generator_model,
        "max_tokens": 4096,
        "temperature": 0,
        "seed": settings.llm_executor_seed,
        # More effort than the agent: the solver's answer is half of the answer-key cross-check.
        "reasoning_effort": "medium",
    }


def _request_kwargs(call_settings: dict) -> dict:
    kwargs: dict = {
        "max_tokens": call_settings["max_tokens"],
        "temperature": call_settings["temperature"],
        "seed": call_settings["seed"],
    }
    if "enable_thinking" in call_settings:
        kwargs["extra_body"] = {"chat_template_kwargs": {"enable_thinking": call_settings["enable_thinking"]}}
    if "reasoning_effort" in call_settings:
        kwargs["reasoning_effort"] = call_settings["reasoning_effort"]
    if call_settings.get("json"):
        # Only for our own judge/classifier calls — never the executor, whose formatting is the player's job.
        kwargs["response_format"] = {"type": "json_object"}
    return kwargs


_RETRY_DELAYS_S = (1, 2, 4, 8)


class NRPClient:
    def __init__(self) -> None:
        # SDK retries off so the policy below is the only one.
        self._client = openai.AsyncOpenAI(
            base_url=settings.nrp_base_url,
            api_key=settings.nrp_api_key,
            max_retries=0,
            timeout=settings.llm_timeout_s,
        )
        self._semaphores: dict[str, asyncio.Semaphore] = {}

    def _sem(self, model: str) -> asyncio.Semaphore:
        # One limiter per model, since NRP's concurrency caps are per model. Created lazily so it
        # binds to the running event loop.
        if model not in self._semaphores:
            limit = settings.llm_judge_concurrency if model == settings.llm_judge_model else None
            self._semaphores[model] = asyncio.Semaphore(limit or settings.llm_executor_concurrency)
        return self._semaphores[model]

    async def chat(self, role: Role, system: str, user: str, call_settings: dict) -> LLMResult:
        messages = [{"role": "system", "content": system}, {"role": "user", "content": user}]
        return await self.complete(role, messages, call_settings)

    async def complete(
        self, role: Role, messages: list[dict], call_settings: dict, tools: list[dict] | None = None
    ) -> LLMResult:
        model = call_settings["model"]
        start = time.perf_counter()
        error = "unknown"
        extra = {"tools": tools} if tools else {}
        if role in (Role.GENERATOR, Role.SOLVER):
            extra["timeout"] = settings.llm_generator_timeout_s  # per-request override of the client default
        async with self._sem(model):
            for attempt in range(len(_RETRY_DELAYS_S) + 1):
                try:
                    response = await self._client.chat.completions.create(
                        model=model, messages=messages, **_request_kwargs(call_settings), **extra
                    )
                except openai.RateLimitError:
                    error = "rate_limited"
                except openai.APITimeoutError:
                    error = "timeout"
                except openai.APIConnectionError:
                    error = "connection_error"
                except openai.APIStatusError as e:
                    error = f"api_error_{e.status_code}"
                    if e.status_code < 500:
                        break  # our request is wrong; retrying won't help
                else:
                    message = response.choices[0].message if response.choices else None
                    text = message.content if message else None
                    calls = (
                        [
                            {"id": c.id, "name": c.function.name, "arguments": c.function.arguments}
                            for c in (getattr(message, "tool_calls", None) or [])
                        ]
                        if message
                        else []
                    )
                    usage = response.usage
                    result = LLMResult(
                        text=text if text else None,
                        error=None if (text or calls) else "empty",
                        model=model,
                        latency_ms=_ms(start),
                        input_tokens=usage.prompt_tokens if usage else None,
                        output_tokens=usage.completion_tokens if usage else None,
                        tool_calls=calls or None,
                    )
                    record_call(role, model, result.latency_ms, result.input_tokens, result.output_tokens, result.error)
                    return result
                if attempt < len(_RETRY_DELAYS_S):
                    await asyncio.sleep(_RETRY_DELAYS_S[attempt] + random.uniform(0, 0.5))
        record_call(role, model, _ms(start), None, None, error)
        return LLMResult(text=None, error=error, model=model, latency_ms=_ms(start))

    async def embed(self, texts: list[str]) -> list[list[float]] | None:
        model = settings.llm_embed_model
        start = time.perf_counter()
        async with self._sem(model):
            for attempt in range(len(_RETRY_DELAYS_S) + 1):
                try:
                    response = await self._client.embeddings.create(model=model, input=texts)
                except (openai.RateLimitError, openai.APITimeoutError, openai.APIConnectionError):
                    pass
                except openai.APIStatusError as e:
                    if e.status_code < 500:
                        break
                else:
                    record_call(
                        Role.EMBED,
                        model,
                        _ms(start),
                        response.usage.prompt_tokens if response.usage else None,
                        None,
                        None,
                    )
                    return [d.embedding for d in response.data]
                if attempt < len(_RETRY_DELAYS_S):
                    await asyncio.sleep(_RETRY_DELAYS_S[attempt] + random.uniform(0, 0.5))
        record_call(Role.EMBED, model, _ms(start), None, None, "embed_failed")
        return None


class FakeLLMClient:
    """Deterministic stand-in for tests and LLM_FAKE=1 runs.

    `handler(role, system, user)` takes precedence when it returns a string; otherwise `responses`
    maps the user message to the reply, falling back to `default`. A reply starting with "!error:"
    becomes an LLMResult error.
    """

    def __init__(
        self,
        responses: dict[str, str] | None = None,
        default: str = "{}",
        handler: Callable[[Role, str, str], str | None] | None = None,
    ) -> None:
        self.responses = responses or {}
        self.default = default
        self.handler = handler
        self.calls: list[dict] = []
        self.script: list = []

    async def complete(
        self, role: Role, messages: list[dict], call_settings: dict, tools: list[dict] | None = None
    ) -> LLMResult:
        """Agent turns: `script` is a list of LLMResults (or callables taking the messages) returned in order."""
        self.calls.append({"role": role, "messages": messages, "settings": call_settings, "tools": tools})
        step = self.script.pop(0) if self.script else LLMResult(text="done", error=None, model="fake", latency_ms=1)
        return step(messages) if callable(step) else step

    async def embed(self, texts: list[str]) -> list[list[float]] | None:
        # Hashed bag of words: near-identical texts get near-identical vectors and different topics don't, which
        # is all the duplicate check needs. crc32 keeps it stable across processes.
        vectors = []
        for t in texts:
            # Same width as the real model, since MariaDB's VECTOR(n) column rejects any other size.
            vec = [0.0] * settings.llm_embed_dims
            for word in re.findall(r"[a-z]+", t.lower()):
                vec[zlib.crc32(word.encode()) % settings.llm_embed_dims] += 1.0
            vectors.append(vec)
        return vectors

    async def chat(self, role: Role, system: str, user: str, call_settings: dict) -> LLMResult:
        self.calls.append({"role": role, "system": system, "user": user, "settings": call_settings})
        text = self.handler(role, system, user) if self.handler else None
        if text is None:
            text = self.responses.get(user, self.default)
        if text.startswith("!error:"):
            return LLMResult(text=None, error=text.removeprefix("!error:"), model="fake", latency_ms=1)
        return LLMResult(text=text, error=None, model="fake", latency_ms=1, input_tokens=10, output_tokens=5)


def extract_json(text: str | None) -> dict | None:
    """Parse a JSON object from our own judge/classifier replies (fences or stray prose tolerated)."""
    if not text:
        return None
    text = re.sub(r"^```(?:json)?\s*|\s*```$", "", text.strip())
    try:
        value = json.loads(text)
    except json.JSONDecodeError:
        start, end = text.find("{"), text.rfind("}")
        if start == -1 or end <= start:
            return None
        try:
            value = json.loads(text[start : end + 1])
        except json.JSONDecodeError:
            return None
    return value if isinstance(value, dict) else None


def _ms(start: float) -> int:
    return int((time.perf_counter() - start) * 1000)


_client: LLMClient | None = None


def get_llm() -> LLMClient:
    global _client
    if _client is None:
        _client = FakeLLMClient() if settings.llm_fake else NRPClient()
    return _client


def provider_status(llm: "LLMClient") -> str:
    """Cheap reachability check for /api/health?deep=1: lists models, never runs one (plans/15)."""
    if isinstance(llm, FakeLLMClient):
        return "fake"
    client = openai.OpenAI(base_url=settings.nrp_base_url, api_key=settings.nrp_api_key, max_retries=0, timeout=5.0)
    try:
        models = {m.id for m in client.models.list()}
    except openai.APIError as e:
        return f"error: {type(e).__name__}"
    return "ok" if settings.llm_executor_model in models else f"error: {settings.llm_executor_model} not offered"
