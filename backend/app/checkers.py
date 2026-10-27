"""Deterministic scorers for ranked tasks. Each returns a score in [0, 1]."""

import json
import re
import sqlite3
import time
from collections import Counter
from collections.abc import Callable


def exact(output: str, expected: str) -> float:
    return 1.0 if output.strip() == expected.strip() else 0.0


def _norm(s: str) -> str:
    return re.sub(r"\s+", " ", s).strip().casefold()


def normalized(output: str, expected: str) -> float:
    return 1.0 if _norm(output) == _norm(expected) else 0.0


def json_equal(output: str, expected: str) -> float:
    # Strict on purpose: getting the model to emit bare JSON is part of the skill.
    try:
        return 1.0 if json.loads(output) == json.loads(expected) else 0.0
    except (json.JSONDecodeError, TypeError):
        return 0.0


def json_fields(output: str, expected: str) -> float:
    """Partial credit (plans/17): share of expected keys with the right value; extra keys count as wrong."""
    want = json.loads(expected)
    try:
        got = json.loads(output)
    except (json.JSONDecodeError, TypeError):
        return 0.0
    if not isinstance(got, dict):
        return 0.0
    correct = sum(1 for k, v in want.items() if k in got and got[k] == v)
    extra = sum(1 for k in got if k not in want)
    return correct / (len(want) + extra) if want or extra else 1.0


_ANSWER_LINE = re.compile(r"^ANSWER:\s*(.+?)\s*$")


def final_answer(output: str, expected: str) -> float:
    """Reasoning is allowed; only the last `ANSWER: …` line is scored (plans/17)."""
    answer = None
    for line in output.splitlines():
        # Tolerate markdown emphasis around the line, nothing else.
        m = _ANSWER_LINE.match(line.strip().strip("*`").replace("**", "").strip())
        if m:
            answer = m.group(1)
    if answer is None:
        return 0.0
    return 1.0 if _norm(answer).rstrip(".") == _norm(expected) else 0.0


# --- sql_result: runs model-written SQL against a fixed, tiny, in-memory fixture --------------------------

SQL_FIXTURE = """
CREATE TABLE orders (
  id INTEGER PRIMARY KEY, customer TEXT NOT NULL, placed_at TEXT NOT NULL,
  total REAL NOT NULL, status TEXT NOT NULL, shipped_at TEXT
);
INSERT INTO orders VALUES
 (1,  'acme',     '2026-02-28', 50.00,  'paid',      '2026-03-02'),
 (2,  'acme',     '2026-03-01', 120.00, 'paid',      NULL),
 (3,  'globex',   '2026-03-15', 49.99,  'paid',      '2026-03-16'),
 (4,  'globex',   '2026-03-31', 50.00,  'pending',   NULL),
 (5,  'initech',  '2026-04-01', 75.50,  'paid',      '2026-04-03'),
 (6,  'initech',  '2026-03-10', 300.00, 'refunded',  '2026-03-11'),
 (7,  'umbrella', '2026-03-20', 0.00,   'cancelled', NULL),
 (8,  'umbrella', '2026-01-05', 15.25,  'paid',      '2026-01-07'),
 (9,  'acme',     '2026-03-31', 50.01,  'paid',      '2026-04-01'),
 (10, 'hooli',    '2026-02-14', 999.00, 'pending',   NULL),
 (11, 'hooli',    '2026-03-05', 10.00,  'paid',      '2026-03-05'),
 (12, 'globex',   '2025-12-31', 200.00, 'paid',      '2026-01-02');
"""
_SQL_MAX_ROWS = 200
_SQL_TIMEOUT_S = 1.0
_SQL_ALLOWED = {sqlite3.SQLITE_SELECT, sqlite3.SQLITE_READ, sqlite3.SQLITE_FUNCTION}


class _SQLRejected(Exception):
    pass


def _authorizer(action: int, arg1, arg2, db_name, trigger) -> int:
    # Read-only on the fixture: no writes, ATTACH, PRAGMA, or schema access.
    if action not in _SQL_ALLOWED:
        return sqlite3.SQLITE_DENY
    if action == sqlite3.SQLITE_READ and arg1 != "orders":
        return sqlite3.SQLITE_DENY
    return sqlite3.SQLITE_OK


def run_sql(query: str) -> tuple[list[tuple], bool]:
    """Run one SELECT on a fresh fixture. Returns (rows, ordered). Raises _SQLRejected on anything else."""
    q = query.strip().rstrip(";").strip()
    if not re.match(r"(?is)^(select|with)\b", q) or ";" in q:
        raise _SQLRejected("not a single SELECT")
    conn = sqlite3.connect(":memory:")
    try:
        conn.executescript(SQL_FIXTURE)
        conn.set_authorizer(_authorizer)
        deadline = time.monotonic() + _SQL_TIMEOUT_S
        conn.set_progress_handler(lambda: 1 if time.monotonic() > deadline else 0, 10_000)
        try:
            rows = conn.execute(q).fetchmany(_SQL_MAX_ROWS + 1)
        except sqlite3.Error as e:
            raise _SQLRejected(str(e)) from e
        if len(rows) > _SQL_MAX_ROWS:
            raise _SQLRejected("too many rows")
        return rows, bool(re.search(r"(?i)\border\s+by\b", q))
    finally:
        conn.close()


def sql_result(output: str, expected: str) -> float:
    """Expected is the reference query; any query returning the same rows scores 1 (plans/17)."""
    want, ordered = run_sql(expected)
    try:
        got, _ = run_sql(output)
    except _SQLRejected:
        return 0.0
    if ordered:
        return 1.0 if got == want else 0.0
    return 1.0 if Counter(got) == Counter(want) else 0.0


CHECKERS: dict[str, Callable[[str, str], float]] = {
    "exact": exact,
    "normalized": normalized,
    "json_equal": json_equal,
    "json_fields": json_fields,
    "final_answer": final_answer,
    "sql_result": sql_result,
}


def score(checker: str, output: str, expected: str) -> float:
    if checker not in CHECKERS:
        raise ValueError(f"unknown checker: {checker}")
    return CHECKERS[checker](output, expected)
