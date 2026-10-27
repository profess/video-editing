"""NRP LLM client wrapper (plans/04).

Callers pick a role, never a model or sampling params, so every player's prompt runs
under identical settings. Failures come back as LLMResult.error — never raised — so
judging can turn them into per-case errors.
"""

import asyncio
import enum
import random
import time
from dataclasses import dataclass
from typing import Protocol

import openai

from app.config import settings


class Role(enum.StrEnum):
    EXECUTOR = "executor"


@dataclass
class LLMResult:
    text: str | None
    error: str | None
    model: str
    latency_ms: int
    input_tokens: int | None = None
    output_tokens: int | None = None


class LLMClient(Protocol):
    async def chat(self, role: Role, system: str, user: str, executor_settings: dict) -> LLMResult: ...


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
        self._semaphore: asyncio.Semaphore | None = None

    def _sem(self) -> asyncio.Semaphore:
        # Created lazily so it binds to the running event loop.
        if self._semaphore is None:
            self._semaphore = asyncio.Semaphore(settings.llm_executor_concurrency)
        return self._semaphore

    async def chat(self, role: Role, system: str, user: str, executor_settings: dict) -> LLMResult:
        model = executor_settings["model"]
        start = time.perf_counter()
        error = "unknown"
        async with self._sem():
            for attempt in range(len(_RETRY_DELAYS_S) + 1):
                try:
                    response = await self._client.chat.completions.create(
                        model=model,
                        messages=[{"role": "system", "content": system}, {"role": "user", "content": user}],
                        max_tokens=executor_settings["max_tokens"],
                        temperature=executor_settings["temperature"],
                        seed=executor_settings["seed"],
                        extra_body={"chat_template_kwargs": {"enable_thinking": executor_settings["enable_thinking"]}},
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
                    text = response.choices[0].message.content if response.choices else None
                    usage = response.usage
                    return LLMResult(
                        text=text if text else None,
                        error=None if text else "empty",
                        model=model,
                        latency_ms=_ms(start),
                        input_tokens=usage.prompt_tokens if usage else None,
                        output_tokens=usage.completion_tokens if usage else None,
                    )
                if attempt < len(_RETRY_DELAYS_S):
                    await asyncio.sleep(_RETRY_DELAYS_S[attempt] + random.uniform(0, 0.5))
        return LLMResult(text=None, error=error, model=model, latency_ms=_ms(start))


class FakeLLMClient:
    """Deterministic stand-in for tests and LLM_FAKE=1 runs.

    `responses` maps a case input to the text to return (or an Exception-like error string
    prefixed with "!error:"); unknown inputs get `default`.
    """

    def __init__(self, responses: dict[str, str] | None = None, default: str = "{}") -> None:
        self.responses = responses or {}
        self.default = default
        self.calls: list[dict] = []

    async def chat(self, role: Role, system: str, user: str, executor_settings: dict) -> LLMResult:
        self.calls.append({"role": role, "system": system, "user": user, "settings": executor_settings})
        text = self.responses.get(user, self.default)
        if text.startswith("!error:"):
            return LLMResult(text=None, error=text.removeprefix("!error:"), model="fake", latency_ms=1)
        return LLMResult(text=text, error=None, model="fake", latency_ms=1, input_tokens=10, output_tokens=5)


def _ms(start: float) -> int:
    return int((time.perf_counter() - start) * 1000)


_client: LLMClient | None = None


def get_llm() -> LLMClient:
    global _client
    if _client is None:
        _client = FakeLLMClient() if settings.llm_fake else NRPClient()
    return _client
