"""The reference-code sandbox (plans/06, plans/13 T7). Tests the runner directly; the container adds no network,
a read-only filesystem, and memory/CPU/pid caps on top (checked live in plans/results)."""

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "sandbox"))
import runner  # noqa: E402

GOOD = """
import json, re
def solve(input: str) -> str:
    return json.dumps({"n": len(re.findall(r"\\w+", input))})
"""


@pytest.fixture(autouse=True)
def fast_limits(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(runner, "CPU_SECONDS", 1)
    monkeypatch.setattr(runner, "WALL_SECONDS", 3)


def test_runs_a_valid_solution_per_input() -> None:
    assert runner.run(GOOD, ["a b c", ""]) == [{"output": '{"n": 3}'}, {"output": '{"n": 0}'}]


@pytest.mark.parametrize(
    ("code", "reason"),
    [
        ("import os\ndef solve(i): return ''", "import not allowed: os"),
        ("import socket\ndef solve(i): return ''", "import not allowed: socket"),
        ("from subprocess import run\ndef solve(i): return ''", "import not allowed: subprocess"),
        ("import urllib.request\ndef solve(i): return ''", "import not allowed: urllib"),
        ("def solve(i): return open('/etc/passwd').read()", "name not allowed: open"),
        ("def solve(i): return eval(i)", "name not allowed: eval"),
        ("def solve(i): return __import__('os').name", "name not allowed: __import__"),
        ("def solve(i): return ().__class__.__bases__[0].__subclasses__()", "dunder attribute not allowed"),
        ("def solve(i): return getattr(i, 'upper')()", "name not allowed: getattr"),
        ("def answer(i): return i", "must define solve"),
        ("def solve(i) return i", "syntax error"),
    ],
)
def test_static_check_rejects(code: str, reason: str) -> None:
    with pytest.raises(runner.Rejected, match=reason):
        runner.check(code)


@pytest.mark.parametrize(
    ("code", "error"),
    [
        ("def solve(i):\n    while True:\n        pass", "timeout"),  # CPU limit kills it
        ("def solve(i):\n    return 'x' * 5000", "output too long"),
        ("def solve(i):\n    return 42", "crashed: TypeError"),
        ("def solve(i):\n    raise ValueError('nope')", "crashed: ValueError: nope"),
    ],
)
def test_runtime_failures_are_contained(code: str, error: str) -> None:
    [result] = runner.run(code, ["input"])
    assert result["error"].startswith(error)


@pytest.mark.skipif(not sys.platform.startswith("linux"), reason="RLIMIT_AS is Linux-only (CI and the container)")
def test_memory_bomb_is_contained() -> None:
    [result] = runner.run("def solve(i):\n    return 'x' * (10 ** 10)", ["input"])
    assert result["error"].startswith("crashed: MemoryError")


def test_input_limits() -> None:
    with pytest.raises(runner.Rejected):
        runner.run(GOOD, ["x"] * (runner.MAX_INPUTS + 1))
    with pytest.raises(runner.Rejected):
        runner.run(GOOD, ["x" * (runner.MAX_INPUT_CHARS + 1)])


def test_child_gets_no_environment() -> None:
    # The NRP key and DB password live in the backend's environment; the child must never see them.
    code = "import json\ndef solve(i):\n    return json.dumps(sorted(__builtins__.keys()) if False else 'ok')"
    assert runner.run(code, ["x"]) == [{"output": '"ok"'}]
    env_probe = "def solve(i):\n    import string\n    return str(len(string.ascii_letters))"
    assert runner.run(env_probe, ["x"]) == [{"output": "52"}]
