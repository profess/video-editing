"""Runs untrusted, LLM-written reference solutions (plans/06, plans/13 T7). Standard library only.

Two layers, on top of the container's own (no network, read-only filesystem, non-root, memory/pid/CPU caps):
1. A static check: only allowlisted stdlib imports, no dunder attribute access, no eval/exec/open/__import__.
2. Each input runs in a fresh `python -I -S` subprocess with CPU-time and memory rlimits and a wall-clock timeout.
"""

import ast
import json
import resource
import signal
import subprocess
import sys

ALLOWED_IMPORTS = {
    "calendar", "collections", "datetime", "decimal", "fractions", "functools", "itertools", "json", "math", "re",
    "statistics", "string", "unicodedata",
}  # fmt: skip
FORBIDDEN_NAMES = {
    "__import__", "breakpoint", "compile", "delattr", "dir", "eval", "exec", "getattr", "globals", "locals",
    "memoryview", "open", "setattr", "vars",
}  # fmt: skip
MAX_CODE_CHARS = 20_000
MAX_INPUTS = 20
MAX_INPUT_CHARS = 5_000
MAX_OUTPUT_CHARS = 2_048
CPU_SECONDS = 5
MEMORY_BYTES = 256 * 1024 * 1024
WALL_SECONDS = 10

# Runs inside the child: defines solve() from the submitted code and prints its result as JSON.
HARNESS = r"""
import json, sys
payload = json.loads(sys.stdin.read())
scope = {"__name__": "solution"}
exec(compile(payload["code"], "<solution>", "exec"), scope)
out = scope["solve"](payload["input"])
if not isinstance(out, str):
    raise TypeError("solve() must return str, got " + type(out).__name__)
sys.stdout.write(json.dumps({"output": out}))
"""


class Rejected(ValueError):
    pass


def check(code: str) -> None:
    """Static allowlist check. Raises Rejected with a reason the generator agent can act on."""
    if len(code) > MAX_CODE_CHARS:
        raise Rejected("code too long")
    try:
        tree = ast.parse(code)
    except SyntaxError as e:
        raise Rejected(f"syntax error: {e.msg} (line {e.lineno})") from None
    defines_solve = False
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            names = [a.name.split(".")[0] for a in node.names]
        elif isinstance(node, ast.ImportFrom):
            names = [(node.module or "").split(".")[0]]
        else:
            names = []
        for name in names:
            if name not in ALLOWED_IMPORTS:
                raise Rejected(f"import not allowed: {name}")
        if isinstance(node, ast.Attribute) and node.attr.startswith("__"):
            raise Rejected(f"dunder attribute not allowed: {node.attr}")
        if isinstance(node, ast.Name) and node.id in FORBIDDEN_NAMES:
            raise Rejected(f"name not allowed: {node.id}")
        if isinstance(node, ast.FunctionDef) and node.name == "solve":
            defines_solve = True
    if not defines_solve:
        raise Rejected("must define solve(input: str) -> str")


def _limits() -> None:  # runs in the child before exec
    limits = [
        (resource.RLIMIT_CPU, CPU_SECONDS),
        (resource.RLIMIT_AS, MEMORY_BYTES),  # Linux (the container); macOS rejects it, so local runs skip it
        (resource.RLIMIT_FSIZE, 0),  # no file writes
        (resource.RLIMIT_CORE, 0),
    ]
    for kind, value in limits:
        try:
            resource.setrlimit(kind, (value, value))
        except (ValueError, OSError):
            if sys.platform.startswith("linux"):
                raise


def run_one(code: str, case_input: str) -> dict:
    payload = json.dumps({"code": code, "input": case_input})
    try:
        proc = subprocess.run(  # noqa: S603 - fixed argv, no shell; the code is passed on stdin
            [sys.executable, "-I", "-S", "-c", HARNESS],
            input=payload,
            capture_output=True,
            text=True,
            timeout=WALL_SECONDS,
            preexec_fn=_limits,  # noqa: PLW1509 - single-threaded server, so fork+setrlimit is safe
            env={},
        )
    except subprocess.TimeoutExpired:
        return {"error": "timeout"}
    if proc.returncode < 0:  # killed by a signal: SIGXCPU when the CPU limit hits, SIGKILL on memory pressure
        sig = -proc.returncode
        return {"error": "timeout" if sig in (signal.SIGXCPU, signal.SIGKILL) else f"killed by signal {sig}"}
    if proc.returncode != 0:
        last = (proc.stderr.strip().splitlines() or ["crashed"])[-1]
        return {"error": f"crashed: {last[:300]}"}
    try:
        output = json.loads(proc.stdout)["output"]
    except (json.JSONDecodeError, KeyError):
        return {"error": "no output"}
    if len(output) > MAX_OUTPUT_CHARS:
        return {"error": "output too long"}
    return {"output": output}


def run(code: str, inputs: list[str]) -> list[dict]:
    check(code)
    if len(inputs) > MAX_INPUTS or any(not isinstance(i, str) or len(i) > MAX_INPUT_CHARS for i in inputs):
        raise Rejected(f"at most {MAX_INPUTS} string inputs of {MAX_INPUT_CHARS} chars")
    return [run_one(code, i) for i in inputs]
