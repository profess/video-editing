"""make_room on add_clip and move_clip (plan 04 §4.1): every canonical case R1-R16.
The frontend implements the same rows in features/timeline/geometry.test.ts."""

from dataclasses import dataclass
from typing import Any

import pytest

from app.operations import apply_operation
from tests.support.assertions import assert_no_overlaps, assert_rejected, assert_timeline
from tests.support.dsl import ProjectBuilder, a, project, s

A, B, C = a("a", s(5)), a("b", s(5)), a("c", s(5))
NEW = a("new", s(3))


def abc() -> ProjectBuilder:
    """A 0-5 s, B 5-10 s, C 10-15 s, plus the 3 s asset 'new' in the library."""
    return project().clip("A", asset=A).clip("B", asset=B).clip("C", asset=C).asset(NEW)


def a_gap_c() -> ProjectBuilder:
    """A 0-5 s, gap, C 10-15 s."""
    return project().clip("A", asset=A).gap(s(5)).clip("C", asset=C).asset(NEW)


def drop_new(at: float) -> tuple[str, dict[str, Any]]:
    return "add_clip", {"asset_id": "new", "timeline_start_ms": s(at), "make_room": True}


def move(clip: str, at: float) -> tuple[str, dict[str, Any]]:
    return "move_clip", {"clip_id": clip, "timeline_start_ms": s(at), "make_room": True}


@dataclass
class Case:
    id: str
    start: ProjectBuilder
    edit: tuple[str, dict[str, Any]]
    video: str
    text: str | None = None


CASES = [
    Case(
        "R1 library drop onto B, nearer its start",
        abc(),
        drop_new(6),
        "[A 0s-5s a@0s] [n1 5s-8s new@0s] [B 8s-13s b@0s] [C 13s-18s c@0s]",
    ),
    Case(
        "R2 library drop onto B, nearer its end",
        abc(),
        drop_new(9),
        "[A 0s-5s a@0s] [B 5s-10s b@0s] [n1 10s-13s new@0s] [C 13s-18s c@0s]",
    ),
    Case(
        "R3 a tie goes to the start",
        abc(),
        drop_new(7.5),
        "[A 0s-5s a@0s] [n1 5s-8s new@0s] [B 8s-13s b@0s] [C 13s-18s c@0s]",
    ),
    Case(
        "R4 exactly on a boundary counts as inside the clip that starts there",
        abc(),
        drop_new(5),
        "[A 0s-5s a@0s] [n1 5s-8s new@0s] [B 8s-13s b@0s] [C 13s-18s c@0s]",
    ),
    Case(
        "R5 after the end",
        abc(),
        drop_new(20),
        "[A 0s-5s a@0s] [B 5s-10s b@0s] [C 10s-15s c@0s] [gap 15s-20s] [n1 20s-23s new@0s]",
    ),
    Case(
        "R6 gap that fits: placed exactly, nothing moves",
        a_gap_c(),
        drop_new(6),
        "[A 0s-5s a@0s] [gap 5s-6s] [n1 6s-9s new@0s] [gap 9s-10s] [C 10s-15s c@0s]",
    ),
    Case(
        "R7 gap too small: later clips move by the shortfall",
        a_gap_c(),
        drop_new(8),
        "[A 0s-5s a@0s] [gap 5s-8s] [n1 8s-11s new@0s] [C 11s-16s c@0s]",
    ),
    Case(
        "R8 text follows the simple sync-lock",
        abc().text("T1", "one", at=s(4), dur=s(2)).text("T2", "two", at=s(12), dur=s(1)),
        drop_new(6),
        "[A 0s-5s a@0s] [n1 5s-8s new@0s] [B 8s-13s b@0s] [C 13s-18s c@0s]",
        text='[T1 4s-6s "one" bottom] [T2 15s-16s "two" bottom]',
    ),
    Case(
        "R9 move C onto A, nearer its start: reorder to the front",
        abc(),
        move("C", 1),
        "[C 0s-5s c@0s] [A 5s-10s a@0s] [B 10s-15s b@0s]",
    ),
    Case(
        "R10 move A onto C, nearer its end: reorder to the end",
        abc(),
        move("A", 14),
        "[B 0s-5s b@0s] [C 5s-10s c@0s] [A 10s-15s a@0s]",
    ),
    Case(
        "R11 move A onto C, nearer its start",
        abc(),
        move("A", 11),
        "[B 0s-5s b@0s] [A 5s-10s a@0s] [C 10s-15s c@0s]",
    ),
    Case(
        "R12 move into free space after the end: the old slot stays",
        abc(),
        move("A", 20),
        "[gap 0s-5s] [B 5s-10s b@0s] [C 10s-15s c@0s] [gap 15s-20s] [A 20s-25s a@0s]",
    ),
    Case(
        "R13 move into a gap too small: push by the shortfall, the old slot stays",
        project().clip("A", asset=A).gap(s(5)).clip("C", asset=C).gap(s(5)).clip("B", asset=B),
        move("B", 7),
        "[A 0s-5s a@0s] [gap 5s-7s] [B 7s-12s b@0s] [C 12s-17s c@0s]",
    ),
    Case(
        "R14 a nudge into its own space pushes by the shortfall",
        abc(),
        move("B", 6),
        "[A 0s-5s a@0s] [gap 5s-6s] [B 6s-11s b@0s] [C 11s-16s c@0s]",
    ),
    Case(
        "R15 a reorder that changes nothing",
        abc(),
        move("B", 4),
        "[A 0s-5s a@0s] [B 5s-10s b@0s] [C 10s-15s c@0s]",
    ),
]


@pytest.mark.parametrize("case", CASES, ids=lambda c: c.id)
def test_make_room(case: Case) -> None:
    doc, ctx = case.start.build()
    name, params = case.edit
    result = apply_operation(doc, name, params, ctx)
    assert_timeline(result.document, case.video, text=case.text)
    assert_no_overlaps(result.document)


@pytest.mark.parametrize("edit", [drop_new(-1), move("B", -1)], ids=["add_clip", "move_clip"])
def test_r16_negative_start_is_rejected(edit: tuple[str, dict[str, Any]]) -> None:
    doc, ctx = abc().build()
    name, params = edit
    assert_rejected(lambda: apply_operation(doc, name, params, ctx), rule="negative_time")


@pytest.mark.parametrize(
    ("name", "params"),
    [
        ("add_clip", {"asset_id": "new", "timeline_start_ms": s(6)}),
        ("move_clip", {"clip_id": "C", "timeline_start_ms": s(1)}),
    ],
    ids=["add_clip", "move_clip"],
)
def test_without_make_room_overlaps_are_still_rejected(name: str, params: dict[str, Any]) -> None:
    doc, ctx = abc().build()
    assert_rejected(lambda: apply_operation(doc, name, params, ctx), rule="overlap")
