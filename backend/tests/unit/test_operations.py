"""Operation behaviour, table-driven. Each case builds its own project with the DSL."""

from dataclasses import dataclass
from typing import Any

import pytest

from app.operations import apply_operation
from tests.support.assertions import assert_no_overlaps, assert_rejected, assert_timeline
from tests.support.dsl import ProjectBuilder, a, project, s

A1 = a("a1", s(15))
A2 = a("a2", s(20))
A3 = a("a3", s(10))


def three_clips() -> ProjectBuilder:
    """c1 0-15s, c2 15-35s, c3 35-45s."""
    return project().clip("c1", asset=A1).clip("c2", asset=A2).clip("c3", asset=A3)


@dataclass
class Case:
    id: str
    given: ProjectBuilder
    op: str
    params: dict[str, Any]
    video: str | None = None
    text: str | None = None
    created: list[str] | None = None


HAPPY = [
    # --- add_clip ---
    Case(
        "add_clip appends after last clip",
        project().clip("c1", asset=A1).asset(A3),
        "add_clip",
        {"asset_id": "a3"},
        video="[c1 0s-15s a1@0s] [n1 15s-25s a3@0s]",
        created=["n1"],
    ),
    Case(
        "add_clip at explicit time with source range",
        project().asset(A2),
        "add_clip",
        {"asset_id": "a2", "timeline_start_ms": 5000, "source_in_ms": 2000, "source_out_ms": 4000},
        video="[gap 0s-5s] [n1 5s-7s a2@2s]",
    ),
    Case(
        "add_clip into a gap",
        project().clip("c1", asset=A3).gap(s(10)).clip("c2", asset=A3).asset(A1),
        "add_clip",
        {"asset_id": "a1", "timeline_start_ms": 10000, "source_out_ms": 5000},
        video="[c1 0s-10s a3@0s] [n1 10s-15s a1@0s] [gap 15s-20s] [c2 20s-30s a3@0s]",
    ),
    # --- delete_clip ---
    Case(
        "delete_clip leaves a gap",
        three_clips(),
        "delete_clip",
        {"clip_id": "c2"},
        video="[c1 0s-15s a1@0s] [gap 15s-35s] [c3 35s-45s a3@0s]",
    ),
    Case(
        "delete_clip ripple closes the gap",
        three_clips(),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        video="[c1 0s-15s a1@0s] [c3 15s-25s a3@0s]",
    ),
    Case(
        "delete_clip ripple moves later text (sync-lock)",
        three_clips()
        .text("t1", "Intro", at=s(0), dur=s(3))
        .text("t3", "Part 3", at=s(35), dur=s(10)),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        text='[t1 0s-3s "Intro" bottom] [t3 15s-25s "Part 3" bottom]',
    ),
    Case(
        "delete_clip ripple leaves text starting inside the deleted clip",
        three_clips().text("t2", "Part 2", at=s(20), dur=s(5)),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        text='[t2 20s-25s "Part 2" bottom]',
    ),
    # --- move_clip ---
    Case(
        "move_clip into free space",
        three_clips(),
        "move_clip",
        {"clip_id": "c3", "timeline_start_ms": 50000},
        video="[c1 0s-15s a1@0s] [c2 15s-35s a2@0s] [gap 35s-50s] [c3 50s-60s a3@0s]",
    ),
    Case(
        "move_clip insert to the beginning reorders",
        three_clips(),
        "move_clip",
        {"clip_id": "c3", "timeline_start_ms": 0, "insert": True},
        video="[c3 0s-10s a3@0s] [c1 10s-25s a1@0s] [c2 25s-45s a2@0s]",
    ),
    Case(
        "move_clip insert between clips",
        three_clips(),
        "move_clip",
        {"clip_id": "c1", "timeline_start_ms": 20000, "insert": True},
        video="[c2 0s-20s a2@0s] [c1 20s-35s a1@0s] [c3 35s-45s a3@0s]",
    ),
    Case(
        "move_clip insert shifts later text right",
        three_clips().text("t1", "Intro", at=s(0), dur=s(3)),
        "move_clip",
        {"clip_id": "c3", "timeline_start_ms": 0, "insert": True},
        text='[t1 10s-13s "Intro" bottom]',
    ),
    # --- trim_clip ---
    Case(
        "trim_clip head with ripple (trim first 5s)",
        three_clips(),
        "trim_clip",
        {"clip_id": "c1", "source_in_ms": 5000, "ripple": True},
        video="[c1 0s-10s a1@5s] [c2 10s-30s a2@0s] [c3 30s-40s a3@0s]",
    ),
    Case(
        "trim_clip tail without ripple leaves a gap",
        three_clips(),
        "trim_clip",
        {"clip_id": "c2", "source_out_ms": 10000},
        video="[c1 0s-15s a1@0s] [c2 15s-25s a2@0s] [gap 25s-35s] [c3 35s-45s a3@0s]",
    ),
    Case(
        "trim_clip longer with ripple pushes later items",
        project()
        .clip("c1", asset=A1, src=(s(0), s(10)))
        .clip("c2", asset=A3)
        .text("t", "x", at=s(10), dur=s(1)),
        "trim_clip",
        {"clip_id": "c1", "source_out_ms": 15000, "ripple": True},
        video="[c1 0s-15s a1@0s] [c2 15s-25s a3@0s]",
        text='[t 15s-16s "x" bottom]',
    ),
    # --- split_clip ---
    Case(
        "split_clip keeps left id, returns right id",
        three_clips(),
        "split_clip",
        {"clip_id": "c2", "at_ms": 20000},
        video="[c1 0s-15s a1@0s] [c2 15s-20s a2@0s] [n1 20s-35s a2@5s] [c3 35s-45s a3@0s]",
        created=["n1"],
    ),
    # --- text ---
    Case(
        "add_text with defaults",
        project(),
        "add_text",
        {"text": "Intro", "timeline_start_ms": 0, "duration_ms": 3000},
        text='[n1 0s-3s "Intro" bottom]',
        created=["n1"],
    ),
    Case(
        "add_text with style",
        project(),
        "add_text",
        {
            "text": "Top",
            "timeline_start_ms": 1000,
            "duration_ms": 500,
            "style": {"position": "top"},
        },
        text='[n1 1s-1.5s "Top" top]',
    ),
    Case(
        "update_text changes text and merges style",
        project().text("t1", "Intro", at=s(0), dur=s(3)),
        "update_text",
        {"text_id": "t1", "text": "Welcome", "style": {"position": "center"}},
        text='[t1 0s-3s "Welcome" center]',
    ),
    Case(
        "delete_text",
        project().text("t1", "Intro", at=s(0), dur=s(3)),
        "delete_text",
        {"text_id": "t1"},
        text="",
    ),
]


@pytest.mark.parametrize("case", HAPPY, ids=lambda c: c.id)
def test_operation_happy_paths(case: Case) -> None:
    doc, ctx = case.given.build()
    result = apply_operation(doc, case.op, case.params, ctx)
    assert_timeline(result.document, case.video, text=case.text)
    assert_no_overlaps(result.document)
    if case.created is not None:
        assert result.created_ids == case.created


def test_operations_do_not_mutate_their_input() -> None:
    doc, ctx = three_clips().build()
    before = doc.model_dump()
    apply_operation(doc, "delete_clip", {"clip_id": "c2", "ripple": True}, ctx)
    assert doc.model_dump() == before


def test_update_text_keeps_unchanged_style_fields() -> None:
    doc, ctx = project().text("t1", "x", at=s(0), dur=s(1), color="#FF0000", font_size=90).build()
    result = apply_operation(
        doc, "update_text", {"text_id": "t1", "style": {"background": True}}, ctx
    )
    style = result.document.text_track.items[0].style
    assert (style.color, style.font_size, style.background) == ("#FF0000", 90, True)


@dataclass
class Rejection:
    id: str
    given: ProjectBuilder
    op: str
    params: dict[str, Any]
    rule: str
    field: str | None = None


REJECTIONS = [
    Rejection("unknown operation", project(), "explode", {}, "unknown_operation"),
    Rejection("read-only tool used as an edit", project(), "get_project", {}, "not_an_edit"),
    Rejection(
        "missing required param",
        project(),
        "split_clip",
        {"clip_id": "c1"},
        "params_invalid",
        "at_ms",
    ),
    # add_clip
    Rejection(
        "add_clip unknown asset",
        project(),
        "add_clip",
        {"asset_id": "nope"},
        "asset_not_found",
        "asset_id",
    ),
    Rejection(
        "add_clip source past asset end",
        project().asset(A1),
        "add_clip",
        {"asset_id": "a1", "source_out_ms": 16000},
        "source_range_invalid",
    ),
    Rejection(
        "add_clip in >= out",
        project().asset(A1),
        "add_clip",
        {"asset_id": "a1", "source_in_ms": 5000, "source_out_ms": 5000},
        "source_range_invalid",
    ),
    Rejection(
        "add_clip shorter than a frame",
        project().asset(A1),
        "add_clip",
        {"asset_id": "a1", "source_out_ms": 10},
        "too_short",
    ),
    Rejection(
        "add_clip negative start",
        project().asset(A1),
        "add_clip",
        {"asset_id": "a1", "timeline_start_ms": -1},
        "negative_time",
        "timeline_start_ms",
    ),
    Rejection(
        "add_clip overlap",
        three_clips(),
        "add_clip",
        {"asset_id": "a1", "timeline_start_ms": 10000},
        "overlap",
        "timeline_start_ms",
    ),
    # delete_clip
    Rejection(
        "delete_clip unknown",
        three_clips(),
        "delete_clip",
        {"clip_id": "x"},
        "clip_not_found",
        "clip_id",
    ),
    # move_clip
    Rejection(
        "move_clip overlap",
        three_clips(),
        "move_clip",
        {"clip_id": "c3", "timeline_start_ms": 0},
        "overlap",
    ),
    Rejection(
        "move_clip insert inside a clip",
        three_clips(),
        "move_clip",
        {"clip_id": "c3", "timeline_start_ms": 5000, "insert": True},
        "inside_clip",
    ),
    Rejection(
        "move_clip negative",
        three_clips(),
        "move_clip",
        {"clip_id": "c3", "timeline_start_ms": -5},
        "negative_time",
    ),
    Rejection(
        "move_clip unknown",
        three_clips(),
        "move_clip",
        {"clip_id": "x", "timeline_start_ms": 0},
        "clip_not_found",
    ),
    # trim_clip
    Rejection(
        "trim_clip nothing", three_clips(), "trim_clip", {"clip_id": "c1"}, "nothing_to_change"
    ),
    Rejection(
        "trim_clip past asset end",
        three_clips(),
        "trim_clip",
        {"clip_id": "c1", "source_out_ms": 15001},
        "source_range_invalid",
    ),
    Rejection(
        "trim_clip in after out",
        three_clips(),
        "trim_clip",
        {"clip_id": "c1", "source_in_ms": 15000},
        "source_range_invalid",
    ),
    Rejection(
        "trim_clip too short",
        three_clips(),
        "trim_clip",
        {"clip_id": "c1", "source_in_ms": 14990},
        "too_short",
    ),
    Rejection(
        "trim_clip longer without ripple overlaps next",
        project().clip("c1", asset=A1, src=(s(0), s(10))).clip("c2", asset=A3),
        "trim_clip",
        {"clip_id": "c1", "source_out_ms": 15000},
        "overlap",
    ),
    # split_clip
    Rejection(
        "split_clip at start",
        three_clips(),
        "split_clip",
        {"clip_id": "c2", "at_ms": 15000},
        "outside_clip",
        "at_ms",
    ),
    Rejection(
        "split_clip outside",
        three_clips(),
        "split_clip",
        {"clip_id": "c2", "at_ms": 40000},
        "outside_clip",
    ),
    Rejection(
        "split_clip leaves sliver",
        three_clips(),
        "split_clip",
        {"clip_id": "c2", "at_ms": 15005},
        "too_short",
    ),
    # text
    Rejection(
        "add_text empty",
        project(),
        "add_text",
        {"text": "  ", "timeline_start_ms": 0, "duration_ms": 1000},
        "text_empty",
        "text",
    ),
    Rejection(
        "add_text too long",
        project(),
        "add_text",
        {"text": "x" * 201, "timeline_start_ms": 0, "duration_ms": 1000},
        "text_too_long",
    ),
    Rejection(
        "add_text too many lines",
        project(),
        "add_text",
        {"text": "a\nb\nc\nd", "timeline_start_ms": 0, "duration_ms": 1000},
        "text_too_long",
    ),
    Rejection(
        "add_text too short",
        project(),
        "add_text",
        {"text": "x", "timeline_start_ms": 0, "duration_ms": 5},
        "too_short",
    ),
    Rejection(
        "add_text negative",
        project(),
        "add_text",
        {"text": "x", "timeline_start_ms": -1, "duration_ms": 1000},
        "negative_time",
    ),
    Rejection(
        "add_text bad color",
        project(),
        "add_text",
        {"text": "x", "timeline_start_ms": 0, "duration_ms": 1000, "style": {"color": "red"}},
        "params_invalid",
        "style.color",
    ),
    Rejection(
        "update_text nothing",
        project().text("t1", "x", at=s(0), dur=s(1)),
        "update_text",
        {"text_id": "t1"},
        "nothing_to_change",
    ),
    Rejection(
        "update_text unknown",
        project(),
        "update_text",
        {"text_id": "t9", "text": "y"},
        "text_not_found",
    ),
    Rejection("delete_text unknown", project(), "delete_text", {"text_id": "t9"}, "text_not_found"),
]


@pytest.mark.parametrize("case", REJECTIONS, ids=lambda c: c.id)
def test_operation_rejections(case: Rejection) -> None:
    doc, ctx = case.given.build()
    assert_rejected(
        lambda: apply_operation(doc, case.op, case.params, ctx), rule=case.rule, field=case.field
    )


@pytest.mark.parametrize(
    "fps, too_short_ms, ok_ms", [(60, 16, 17), (120, 8, 9), (240, 4, 5), (24, 41, 42)]
)
def test_minimum_duration_is_one_frame(fps: int, too_short_ms: int, ok_ms: int) -> None:
    doc, ctx = project(fps=fps).build()
    params = {"text": "x", "timeline_start_ms": 0}
    assert_rejected(
        lambda: apply_operation(doc, "add_text", {**params, "duration_ms": too_short_ms}, ctx),
        rule="too_short",
    )
    apply_operation(doc, "add_text", {**params, "duration_ms": ok_ms}, ctx)
