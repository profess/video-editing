"""Deterministic scorers for ranked tasks. Each returns a score in [0, 1]."""

import json
import re
from collections.abc import Callable


def exact(output: str, expected: str) -> float:
    return 1.0 if output.strip() == expected.strip() else 0.0


def normalized(output: str, expected: str) -> float:
    def norm(s: str) -> str:
        return re.sub(r"\s+", " ", s).strip().casefold()

    return 1.0 if norm(output) == norm(expected) else 0.0


def json_equal(output: str, expected: str) -> float:
    # Strict on purpose: getting the model to emit bare JSON is part of the skill.
    try:
        return 1.0 if json.loads(output) == json.loads(expected) else 0.0
    except (json.JSONDecodeError, TypeError):
        return 0.0


CHECKERS: dict[str, Callable[[str, str], float]] = {
    "exact": exact,
    "normalized": normalized,
    "json_equal": json_equal,
}


def score(checker: str, output: str, expected: str) -> float:
    if checker not in CHECKERS:
        raise ValueError(f"unknown checker: {checker}")
    return CHECKERS[checker](output, expected)
