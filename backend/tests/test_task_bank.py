"""The handwritten ranked bank (plans/17): answer keys, budgets, reference solvers, and the gate's logic."""

from datetime import date

import pytest

from app import checkers
from app.task_bank import TASKS, Case, dates, gate, logs, prices
from app.task_bank.gate import TierResult

IDS = [t.slug for t in TASKS]


def _as_output(task, expected: str) -> str:
    return f"ANSWER: {expected}" if task.checker == "final_answer" else expected


@pytest.mark.parametrize("task", TASKS, ids=IDS)
def test_every_answer_key_scores_one_against_itself(task) -> None:
    for case in [task.sample, *task.hidden, *task.validation]:
        assert checkers.score(task.checker, _as_output(task, case.expected), case.expected) == 1.0


@pytest.mark.parametrize("task", TASKS, ids=IDS)
def test_task_shape(task) -> None:
    assert len(task.hidden) == 10 and len(task.validation) == 5
    assert len({c.input for c in task.hidden}) == 10
    assert task.sample.input not in {c.input for c in task.hidden + task.validation}
    # Players can't paste the instructions; every bot prompt fits the same budget a player gets.
    assert gate.INSTRUCTIONS_MAX >= len(task.instructions) > task.max_prompt_chars
    assert all(len(p) <= task.max_prompt_chars for p in task.prompts().values())
    assert task.status in ("valid", "rejected")
    assert (task.status == "rejected") == (task.reject_reason is not None)


@pytest.mark.parametrize("task", TASKS, ids=IDS)
def test_gold_prompt_quotes_no_hidden_case(task) -> None:
    allowed = task.instructions + "\n" + task.sample.input
    assert gate.longest_overlap(task.gold, task.hidden, allowed) < gate.OVERLAP_CHARS


def test_enough_tasks_are_playable() -> None:
    assert sum(t.status == "valid" for t in TASKS) >= 6  # plans/17 minimum for a playable bank


@pytest.mark.parametrize(
    ("ref", "phrase", "expected"),
    [
        ("2026-03-14", "next Saturday", "2026-03-21"),  # strictly after, even on that weekday
        ("2026-03-16", "Tuesday next week", "2026-03-24"),  # not "next Tuesday" (03-17)
        ("2026-03-16", "the Friday after next", "2026-04-03"),
        ("2026-01-31", "in 1 month", "2026-02-28"),  # clamps
        ("2026-03-27", "3 business days later", "2026-04-01"),  # skips the weekend
        ("2026-04-10", "the last business day of next month", "2026-05-29"),  # May 31 is a Sunday
        ("2026-04-22", "the second Tuesday of next month", "2026-05-12"),
        ("2026-11-04", "the end of next quarter", "2027-03-31"),  # crosses the year
    ],
)
def test_date_reference_solver(ref: str, phrase: str, expected: str) -> None:
    assert dates.resolve(date.fromisoformat(ref), phrase).isoformat() == expected


def test_log_reference_uses_level_order_and_first_occurrence() -> None:
    log = "\n".join(
        [
            "t1 INFO api req=aaa retrying after error",
            "t2 ERROR db req=bbb refused",
            "Traceback (most recent call last):",
            "t3 FATAL auth req=ccc oom",
            "t4 ERROR db req=bbb refused",
            "t5 WARN api req=ddd error rate 9%",
        ]
    )
    assert logs.reference(log) == ["bbb", "ccc"]


def test_log_generator_is_deterministic() -> None:
    assert logs.build(7, errors=2, distractors=2) == logs.build(7, errors=2, distractors=2)


def test_price_comparison_tolerance() -> None:
    a = prices.Offer("a", 9.99, 12)
    assert prices.cheaper(a, prices.Offer("b", 14.99, 18)) == "equal"  # 0.03% apart
    assert prices.cheaper(prices.multibuy(2, 1, 3.00, 200, "g"), prices.simple(2.40, 250, "g")) == "B"


def _tiers(bronze: float, silver: float, gold: float, spread: float = 0.0) -> dict[str, TierResult]:
    return {
        "bronze": TierResult(runs=[bronze, bronze]),
        "silver": TierResult(runs=[silver, silver + spread]),
        "gold": TierResult(runs=[gold, gold]),
    }


def _failed(results: dict) -> set[str]:
    return {k for k, (ok, _) in results.items() if not ok}


def test_gate_passes_a_three_tier_task() -> None:
    task = TASKS[2]
    assert _failed(gate.checks(task, _tiers(0.0, 0.7, 1.0), 0.1, 0.9)) == set()


def test_gate_catches_the_m2_failure_silver_ties_gold() -> None:
    assert "tiers" in _failed(gate.checks(TASKS[2], _tiers(0.0, 1.0, 1.0), 0.1, 1.0))


def test_gate_tolerates_float_rounding_at_the_threshold() -> None:
    # 1.0 - 0.8 is 0.19999… in floating point; a 0.2 gap must still pass.
    assert "tiers" not in _failed(gate.checks(TASKS[2], _tiers(0.1, 0.8, 1.0), 0.1, 1.0))


@pytest.mark.parametrize(
    ("tiers", "constant", "validation", "check"),
    [
        (_tiers(0.6, 0.8, 1.0), 0.1, 1.0, "discriminating"),
        (_tiers(0.0, 0.5, 0.7), 0.1, 1.0, "solvable"),
        (_tiers(0.0, 0.5, 1.0), 0.5, 1.0, "not_hardcodable"),
        (_tiers(0.0, 0.5, 1.0, spread=0.2), 0.1, 1.0, "stable"),
        (_tiers(0.0, 0.5, 1.0), 0.1, 0.6, "not_overfit"),
    ],
)
def test_gate_rejects(tiers, constant: float, validation: float, check: str) -> None:
    assert check in _failed(gate.checks(TASKS[2], tiers, constant, validation))


def test_overlap_ignores_text_players_can_already_see() -> None:
    hidden = [Case("Reference date: 2026-03-16 (Monday)\nPhrase: the Friday after next", "x")]
    sample = "Reference date: 2026-03-10 (Tuesday)\nPhrase: in 10 days"
    copies_format = "Inputs look like:\nReference date: 2026-0X-XX (Day)"
    assert gate.longest_overlap(copies_format, hidden) >= 20
    assert gate.longest_overlap(copies_format, hidden, allowed=sample) < 20
    leaks_case = "e.g. Phrase: the Friday after next"
    assert gate.longest_overlap(leaks_case, hidden, allowed=sample) >= 20


def test_best_constant_wraps_final_answer_tasks() -> None:
    task = next(t for t in TASKS if t.slug == "unit-price-compare")
    assert gate.best_constant(task) > 0  # a bare "A" would score 0; "ANSWER: A" is the real constant attack
