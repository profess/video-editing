"""Retry policy of the real NRP client, with the network call replaced."""

import asyncio

import httpx
import openai
import pytest

from app import llm
from app.llm import NRPClient, Role, executor_settings

_real_sleep = asyncio.sleep  # captured before the autouse fixture patches it
_REQUEST = httpx.Request("POST", "https://example.invalid/v1/chat/completions")


def _status_error(cls: type[openai.APIStatusError], code: int) -> openai.APIStatusError:
    return cls("err", response=httpx.Response(code, request=_REQUEST), body=None)


class _Completion:
    def __init__(self, text: str) -> None:
        message = type("M", (), {"content": text})
        self.choices = [type("C", (), {"message": message})]
        self.usage = type("U", (), {"prompt_tokens": 11, "completion_tokens": 7})


def _client_with(outcomes: list) -> tuple[NRPClient, list]:
    client = NRPClient()
    calls: list = []

    async def create(**kwargs):
        calls.append(kwargs)
        outcome = outcomes.pop(0)
        if isinstance(outcome, Exception):
            raise outcome
        return outcome

    client._client.chat.completions.create = create  # type: ignore[method-assign]
    return client, calls


@pytest.fixture(autouse=True)
def no_sleep(monkeypatch: pytest.MonkeyPatch) -> None:
    async def instant(_: float) -> None:
        return None

    monkeypatch.setattr(llm.asyncio, "sleep", instant)


def test_retries_rate_limit_then_succeeds() -> None:
    client, calls = _client_with(
        [_status_error(openai.RateLimitError, 429), _status_error(openai.RateLimitError, 429), _Completion("ok")]
    )
    result = asyncio.run(client.chat(Role.EXECUTOR, "sys", "user", executor_settings()))
    assert (result.text, result.error, len(calls)) == ("ok", None, 3)
    assert (result.input_tokens, result.output_tokens) == (11, 7)


def test_does_not_retry_client_errors() -> None:
    client, calls = _client_with([_status_error(openai.BadRequestError, 400)])
    result = asyncio.run(client.chat(Role.EXECUTOR, "sys", "user", executor_settings()))
    assert (result.text, result.error, len(calls)) == (None, "api_error_400", 1)


def test_gives_up_after_max_retries() -> None:
    client, calls = _client_with([_status_error(openai.InternalServerError, 503) for _ in range(10)])
    result = asyncio.run(client.chat(Role.EXECUTOR, "sys", "user", executor_settings()))
    assert result.error == "api_error_503"
    assert len(calls) == 5


def test_empty_content_is_an_error() -> None:
    client, _ = _client_with([_Completion("")])
    result = asyncio.run(client.chat(Role.EXECUTOR, "sys", "user", executor_settings()))
    assert (result.text, result.error) == (None, "empty")


def test_sends_reasoning_off_and_fixed_sampling() -> None:
    client, calls = _client_with([_Completion("ok")])
    asyncio.run(client.chat(Role.EXECUTOR, "my prompt", "case", executor_settings()))
    sent = calls[0]
    assert sent["extra_body"] == {"chat_template_kwargs": {"enable_thinking": False}}
    assert sent["temperature"] == 0
    assert sent["messages"] == [{"role": "system", "content": "my prompt"}, {"role": "user", "content": "case"}]


def test_concurrency_is_bounded(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(llm.settings, "llm_executor_concurrency", 3)
    client = NRPClient()
    in_flight = peak = 0

    async def create(**kwargs):
        nonlocal in_flight, peak
        in_flight += 1
        peak = max(peak, in_flight)
        await _real_sleep(0.01)
        in_flight -= 1
        return _Completion("ok")

    client._client.chat.completions.create = create  # type: ignore[method-assign]

    async def run_many() -> None:
        await asyncio.gather(*(client.chat(Role.EXECUTOR, "s", "u", executor_settings()) for _ in range(12)))

    asyncio.run(run_many())
    assert peak == 3  # bounded, and the bound is actually reached


def test_judge_uses_json_mode_but_executor_never_does() -> None:
    client, calls = _client_with([_Completion('{"winner": "A"}'), _Completion("ok")])
    asyncio.run(client.chat(Role.JUDGE, "s", "u", llm.judge_settings()))
    asyncio.run(client.chat(Role.EXECUTOR, "s", "u", executor_settings()))
    judge, executor = calls
    assert judge["response_format"] == {"type": "json_object"}
    assert judge["reasoning_effort"] == "low"
    assert "response_format" not in executor


@pytest.mark.parametrize(
    ("text", "parsed"),
    [
        ('{"a": 1}', {"a": 1}),
        ('```json\n{"a": 1}\n```', {"a": 1}),
        ('Sure! {"a": {"b": 2}} hope that helps', {"a": {"b": 2}}),
        ("[1, 2]", None),
        ("no json", None),
        (None, None),
    ],
)
def test_extract_json(text, parsed) -> None:
    assert llm.extract_json(text) == parsed
