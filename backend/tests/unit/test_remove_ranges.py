"""remove_ranges: cut many timeline ranges in one step (plan 03 §4.14)."""

from dataclasses import dataclass

import pytest

from app.operations import apply_operation
from tests.support.assertions import assert_no_overlaps, assert_rejected, assert_timeline
from tests.support.dsl import ProjectBuilder, a, ms, project, s

A1, A2 = a("a1", s(10)), a("a2", s(10))


def two_clips() -> ProjectBuilder:
    """c1 a1 0-10s, c2 a2 10-20s."""
    return project().clip("c1", asset=A1).clip("c2", asset=A2)


@dataclass
class Case:
    id: str
    start: ProjectBuilder
    ranges: list[tuple[int, int]]
    video: str
    ripple: bool = True
    text: str | None = None
    created: tuple[str, ...] = ()


CASES = [
    Case(
        "middle of one clip splits it and ripples",
        two_clips(),
        [(s(2), s(3))],
        "[c1 0s-2s a1@0s] [n1 2s-9s a1@3s] [c2 9s-19s a2@0s]",
        created=("n1",),
    ),
    Case(
        "several ranges, given out of order",
        two_clips(),
        [(s(12), s(13)), (s(2), s(3))],
        "[c1 0s-2s a1@0s] [n1 2s-9s a1@3s] [c2 9s-11s a2@0s] [n2 11s-18s a2@3s]",
        created=("n1", "n2"),
    ),
    Case(
        "range across a cut trims both clips; ids are kept",
        two_clips(),
        [(s(8), s(12))],
        "[c1 0s-8s a1@0s] [c2 8s-16s a2@2s]",
    ),
    Case(
        "overlapping and touching ranges merge",
        two_clips(),
        [(s(2), s(4)), (s(3), s(5)), (s(5), s(6))],
        "[c1 0s-2s a1@0s] [n1 2s-6s a1@6s] [c2 6s-16s a2@0s]",
        created=("n1",),
    ),
    Case(
        "a whole clip inside the range is removed",
        two_clips(),
        [(s(0), s(10))],
        "[c2 0s-10s a2@0s]",
    ),
    Case(
        "without ripple, gaps stay",
        two_clips(),
        [(s(2), s(3))],
        "[c1 0s-2s a1@0s] [gap 2s-3s] [n1 3s-10s a1@3s] [c2 10s-20s a2@0s]",
        ripple=False,
        created=("n1",),
    ),
    Case(
        "a range over a gap closes it",
        project().clip("c1", asset=A1).gap(s(5)).clip("c2", asset=A2),
        [(s(10), s(15))],
        "[c1 0s-10s a1@0s] [c2 10s-20s a2@0s]",
    ),
    Case(
        "an edge less than one frame inside a clip snaps to the clip edge",
        two_clips(),
        [(ms(10), s(1))],
        "[c1 0s-9s a1@1s] [c2 9s-19s a2@0s]",
    ),
    Case(
        "text after a range moves left; text inside stays",
        two_clips().text("t1", "In", at=s(2.5), dur=s(1)).text("t2", "After", at=s(12), dur=s(1)),
        [(s(2), s(3))],
        "[c1 0s-2s a1@0s] [n1 2s-9s a1@3s] [c2 9s-19s a2@0s]",
        text='[t1 2.5s-3.5s "In" bottom] [t2 11s-12s "After" bottom]',
        created=("n1",),
    ),
]


@pytest.mark.parametrize("case", CASES, ids=lambda c: c.id)
def test_remove_ranges(case: Case) -> None:
    doc, ctx = case.start.build()
    params = {
        "ranges": [{"start_ms": start, "end_ms": end} for start, end in case.ranges],
        "ripple": case.ripple,
    }
    result = apply_operation(doc, "remove_ranges", params, ctx)
    assert_timeline(result.document, case.video, text=case.text)
    assert_no_overlaps(result.document)
    assert tuple(result.created_ids) == case.created


@pytest.mark.parametrize(
    ("ranges", "rule", "field"),
    [
        ([], "params_invalid", "ranges"),
        ([(s(3), s(3))], "params_invalid", "ranges.0"),
        ([(s(5), s(2))], "params_invalid", "ranges.0"),
        ([(s(-1), s(2))], "params_invalid", "ranges.0.start_ms"),
        ([(s(20), s(25))], "nothing_to_remove", "ranges"),
    ],
    ids=["empty", "zero length", "reversed", "negative", "after the end"],
)
def test_remove_ranges_rejections(ranges: list[tuple[int, int]], rule: str, field: str) -> None:
    doc, ctx = two_clips().build()
    params = {"ranges": [{"start_ms": start, "end_ms": end} for start, end in ranges]}
    assert_rejected(
        lambda: apply_operation(doc, "remove_ranges", params, ctx), rule=rule, field=field
    )
