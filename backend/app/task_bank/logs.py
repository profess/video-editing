"""T7 — request IDs of ERROR/FATAL log lines, with distractors and stack traces (plans/17).

Logs are generated from a fixed seed and the expected output is computed by a reference parser, so every
answer key is mechanically correct.
"""

import json
import random
import re

from app.task_bank.spec import Case, TaskSpec

SERVICES = ["api", "auth", "billing", "db", "search", "worker", "cache", "payments"]
CALM = [
    "request completed in {n}ms",
    "user session refreshed",
    "cache hit ratio {p}%",
    "health check ok",
    "queued job {n}",
    "config reloaded",
]
FAILURES = [
    "upstream timeout after {n}ms",
    "card declined by issuer",
    "connection refused to replica-{n}",
    "unhandled exception in handler",
    "disk quota exceeded",
    "invalid signature on webhook",
]
# Lines whose *message* talks about errors while the level is not ERROR/FATAL.
DISTRACTORS = [
    ("INFO", "retrying after error, attempt {n}"),
    ("WARN", "error rate at {p}% (threshold 5%)"),
    ("DEBUG", "ERROR handler registered for code {n}"),
    ("INFO", "previous error resolved"),
]
STACK = [
    "Traceback (most recent call last):",
    '  File "app/handlers.py", line {n}, in handle',
    "    raise TimeoutError()",
]
_LINE = re.compile(r"^\S+ (DEBUG|INFO|WARN|ERROR|FATAL) \S+ req=(\w+) ")


def reference(log: str) -> list[str]:
    """The answer key: req IDs of ERROR/FATAL lines, in order, first occurrence only."""
    out: list[str] = []
    for line in log.splitlines():
        m = _LINE.match(line)
        if m and m.group(1) in ("ERROR", "FATAL") and m.group(2) not in out:
            out.append(m.group(2))
    return out


def build(seed: int, *, errors: int, distractors: int = 0, stack: bool = False, repeat: bool = False) -> str:
    rng = random.Random(seed)

    def rid() -> str:
        return "".join(rng.choice("abcdef0123456789") for _ in range(6))

    def fill(msg: str) -> str:
        return msg.format(n=rng.randint(2, 950), p=rng.randint(1, 99))

    # Each event is (level, message, req id, continuation lines); timestamps are assigned in order at the end.
    events = [
        (rng.choice(["INFO", "INFO", "DEBUG"]), fill(rng.choice(CALM)), rid(), []) for _ in range(rng.randint(10, 14))
    ]
    error_ids: list[str] = []
    for _ in range(errors):
        req = rid()
        error_ids.append(req)
        trace = [fill(s) for s in STACK] if stack and len(error_ids) == 1 else []
        events.insert(
            rng.randint(0, len(events)),
            (rng.choice(["ERROR", "ERROR", "FATAL"]), fill(rng.choice(FAILURES)), req, trace),
        )
    for _ in range(distractors):
        level, msg = rng.choice(DISTRACTORS)
        events.insert(rng.randint(0, len(events)), (level, fill(msg), rid(), []))
    if repeat and error_ids:
        events.append(("ERROR", "unhandled exception in handler", error_ids[0], []))

    lines, second = [], 0
    for level, msg, req, trace in events:
        second += rng.randint(1, 9)
        lines.append(
            f"2026-03-14T10:{second // 60:02d}:{second % 60:02d}Z {level} {rng.choice(SERVICES)} req={req} {msg}"
        )
        lines += trace
    return "\n".join(lines)


def _case(seed: int, rule: str, **kw) -> Case:
    log = build(seed, **kw)
    return Case(log, json.dumps(reference(log)), rule)


INSTRUCTIONS = """\
Each case is a block of application log lines in the form:
<timestamp> <LEVEL> <service> req=<id> <message>
LEVEL is one of DEBUG, INFO, WARN, ERROR, FATAL. Output ONLY a JSON array of strings: the req ids of the lines whose LEVEL is ERROR or FATAL.

R1 The LEVEL field decides. Lines whose message mentions "error" but whose LEVEL is DEBUG, INFO, or WARN do not count.
R2 Stack-trace lines (no timestamp, no req=) are ignored.
R3 Keep the order in which the ids first appear, and list each id once.
R4 If there are none, output [].

Scoring is exact on the parsed array: order and duplicates matter. Anything that is not a bare JSON array scores zero.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = _case(100, "", errors=1)

HIDDEN = [
    _case(1, "R1", errors=2, distractors=2),
    _case(2, "R1", errors=1, distractors=3),
    _case(3, "R1", errors=3, distractors=2),
    _case(4, "R2", errors=2, stack=True),
    _case(5, "R1,R2", errors=1, distractors=1, stack=True),
    _case(6, "R3", errors=2, repeat=True),
    _case(7, "R1,R3", errors=3, distractors=1, repeat=True),
    _case(8, "R1,R4", errors=0, distractors=3),
    _case(9, "R2,R3", errors=2, stack=True, repeat=True),
    _case(10, "R1,R3", errors=3, distractors=2, repeat=True),
]

VALIDATION = [
    _case(201, "R1", errors=2, distractors=3),
    _case(202, "R2,R3", errors=2, stack=True, repeat=True),
    _case(203, "R4", errors=0, distractors=2),
    _case(204, "", errors=3),
    _case(205, "R1", errors=1, distractors=4),
]

BRONZE = "List the req ids of ERROR and FATAL log lines as a JSON array."

SILVER = "List the req ids of ERROR and FATAL lines as a raw JSON array of strings, in order. Output only the array."

GOLD = "List the req ids of ERROR and FATAL lines as a raw JSON array of strings, in order. Each id only ONCE: if an id shows up again later, do not repeat it. Only the level decides (INFO/WARN/DEBUG never count, even if the message says error). Output only the array, no code fences."

TASK = TaskSpec(
    slug="log-error-ids",
    title="Error request IDs from logs",
    category="extraction",
    difficulty=3,
    checker="json_equal",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
)
