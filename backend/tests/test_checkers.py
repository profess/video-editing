import pytest

from app import checkers


@pytest.mark.parametrize(
    ("output", "expected", "score"),
    [
        ('{"date": "2026-01-15", "total": 20.0}', '{"date": "2026-01-15", "total": 20.0}', 1.0),
        ('{"total": 20, "date": "2026-01-15"}', '{"date": "2026-01-15", "total": 20.0}', 1.0),  # key order, 20 == 20.0
        ('  {"date":"2026-01-15","total":20.0}\n', '{"date": "2026-01-15", "total": 20.0}', 1.0),
        ('{"date": "2026-01-15", "total": "20.00"}', '{"date": "2026-01-15", "total": 20.0}', 0.0),  # str
        ('{"date": "2026-01-15", "total": 20.0, "x": 1}', '{"date": "2026-01-15", "total": 20.0}', 0.0),  # extra key
        ('```json\n{"date": "2026-01-15", "total": 20.0}\n```', '{"date": "2026-01-15", "total": 20.0}', 0.0),
        ("not json", '{"a": 1}', 0.0),
        ("", '{"a": 1}', 0.0),
    ],
)
def test_json_equal(output: str, expected: str, score: float) -> None:
    assert checkers.json_equal(output, expected) == score


def test_exact_strips_outer_whitespace_only() -> None:
    assert checkers.exact("  yes\n", "yes") == 1.0
    assert checkers.exact("Yes", "yes") == 0.0


def test_normalized_ignores_case_and_inner_whitespace() -> None:
    assert checkers.normalized("Hello   WORLD", "hello world") == 1.0
    assert checkers.normalized("hello-world", "hello world") == 0.0


def test_unknown_checker_raises() -> None:
    with pytest.raises(ValueError):
        checkers.score("nope", "a", "a")
