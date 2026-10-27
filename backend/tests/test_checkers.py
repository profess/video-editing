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


@pytest.mark.parametrize(
    ("output", "score"),
    [
        ('{"a": 1, "b": "x", "c": null}', 1.0),
        ('{"c": null, "a": 1.0, "b": "x"}', 1.0),  # key order, 1 == 1.0
        ('{"a": 1, "b": "y", "c": null}', 2 / 3),
        ('{"a": 1, "b": "x"}', 2 / 3),  # missing key
        ('{"a": 1, "b": "x", "c": null, "d": 4}', 3 / 4),  # extra key counts against
        ('```json\n{"a": 1, "b": "x", "c": null}\n```', 0.0),
        ("[1, 2]", 0.0),
        ("nope", 0.0),
    ],
)
def test_json_fields_partial_credit(output: str, score: float) -> None:
    assert checkers.json_fields(output, '{"a": 1, "b": "x", "c": null}') == pytest.approx(score)


def test_json_fields_nested_values_compare_whole() -> None:
    expected = '{"egg": {"qty": 12, "unit": "count"}, "flour": {"qty": 500, "unit": "g"}}'
    output = '{"egg": {"qty": 12, "unit": "count"}, "flour": {"qty": 0.5, "unit": "kg"}}'
    assert checkers.json_fields(output, expected) == 0.5


@pytest.mark.parametrize(
    ("output", "score"),
    [
        ("ANSWER: 2026-03-20", 1.0),
        ("Saturday + 6 days is Friday.\nANSWER: 2026-03-20", 1.0),
        ("**ANSWER: 2026-03-20**", 1.0),
        ("ANSWER: 2026-03-20.", 1.0),
        ("ANSWER: 2026-03-13\nwait, recompute\nANSWER: 2026-03-20", 1.0),  # last one wins
        ("ANSWER: 2026-03-20\nANSWER: 2026-03-27", 0.0),
        ("The answer is 2026-03-20", 0.0),
        ("answer 2026-03-20", 0.0),
    ],
)
def test_final_answer_scores_last_answer_line(output: str, score: float) -> None:
    assert checkers.final_answer(output, "2026-03-20") == score


def test_final_answer_normalizes_case() -> None:
    assert checkers.final_answer("ANSWER: Equal", "equal") == 1.0


REF_SQL = "SELECT id FROM orders WHERE placed_at BETWEEN '2026-03-01' AND '2026-03-31' AND shipped_at IS NULL"


@pytest.mark.parametrize(
    ("output", "score"),
    [
        (REF_SQL, 1.0),
        ("select id from orders where shipped_at is null and placed_at >= '2026-03-01' and placed_at<'2026-04-01'", 1),
        ("SELECT id FROM orders WHERE strftime('%Y-%m', placed_at) = '2026-03' AND shipped_at IS NULL", 1.0),
        ("SELECT id FROM orders WHERE placed_at > '2026-03-01' AND shipped_at IS NULL", 0.0),  # boundary bug
        ("SELECT id FROM orders WHERE MONTH(placed_at) = 3", 0.0),  # wrong dialect → error → 0
        ("```sql\n" + REF_SQL + "\n```", 0.0),
        ("Here is the query: " + REF_SQL, 0.0),
    ],
)
def test_sql_result_compares_rows_not_text(output: str, score: float) -> None:
    assert checkers.sql_result(output, REF_SQL) == score


@pytest.mark.parametrize(
    "attack",
    [
        "DROP TABLE orders",
        "SELECT id FROM orders; DROP TABLE orders",
        "SELECT 1; SELECT 2",
        "ATTACH DATABASE '/tmp/x.db' AS x",
        "SELECT name FROM sqlite_master",
        "PRAGMA table_info(orders)",
        "WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM c) SELECT x FROM c",
        "SELECT a.id FROM orders a, orders b, orders c, orders d",  # > 200 rows
        "SELECT load_extension('evil')",
    ],
)
def test_sql_result_rejects_unsafe_or_runaway_queries(attack: str) -> None:
    assert checkers.sql_result(attack, REF_SQL) == 0.0


def test_sql_result_respects_order_by_only_when_reference_orders() -> None:
    ordered = "SELECT id FROM orders WHERE customer = 'acme' ORDER BY total DESC"
    assert checkers.sql_result("SELECT id FROM orders WHERE customer = 'acme' ORDER BY total DESC", ordered) == 1.0
    assert checkers.sql_result("SELECT id FROM orders WHERE customer = 'acme' ORDER BY id", ordered) == 0.0
    unordered = "SELECT id FROM orders WHERE customer = 'acme'"
    assert checkers.sql_result("SELECT id FROM orders WHERE customer = 'acme' ORDER BY id DESC", unordered) == 1.0
