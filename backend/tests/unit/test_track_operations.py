"""Track operations and track-aware placement rules (plans/07-a1 §4.6)."""

from dataclasses import dataclass
from typing import Any

import pytest

from app.domain.document import ProjectDocument
from app.operations import apply_operation
from tests.support.assertions import assert_rejected
from tests.support.dsl import ProjectBuilder, a, project, s

A1 = a("a1", s(10))


def layout(doc: ProjectDocument) -> str:
    """Track stack bottom to top as `id:kind:name`, e.g. 'video:video:Main text:overlay:Text'."""
    return " ".join(f"{t.id}:{t.kind}:{t.name}" for t in doc.tracks)


@dataclass
class Case:
    id: str
    start: ProjectBuilder
    op: str
    params: dict[str, Any]
    layout: str | None = None
    rule: str | None = None
    field: str | None = None


CASES = [
    Case(
        "add video track goes above the top video track, below overlays",
        project(),
        "add_track",
        {"kind": "video"},
        layout="video:video:Main n1:video:Video 2 text:overlay:Text",
    ),
    Case(
        "add overlay track goes on top",
        project(),
        "add_track",
        {"kind": "overlay", "name": "Captions"},
        layout="video:video:Main text:overlay:Text n1:overlay:Captions",
    ),
    Case(
        "add track at an explicit index",
        project(),
        "add_track",
        {"kind": "video", "index": 0},
        layout="n1:video:Video 2 video:video:Main text:overlay:Text",
    ),
    Case(
        "add track index past the end",
        project(),
        "add_track",
        {"kind": "video", "index": 3},
        rule="index_out_of_range",
        field="index",
    ),
    Case(
        "delete the last video track",
        project(),
        "delete_track",
        {"track_id": "video"},
        rule="last_video_track",
    ),
    Case(
        "delete a non-empty track without force",
        project().video_track("v2").clip("b1", asset=A1),
        "delete_track",
        {"track_id": "v2"},
        rule="track_not_empty",
        field="force",
    ),
    Case(
        "delete a non-empty track with force",
        project().video_track("v2").clip("b1", asset=A1),
        "delete_track",
        {"track_id": "v2", "force": True},
        layout="video:video:Main text:overlay:Text",
    ),
    Case(
        "delete a locked track",
        project().video_track("v2", locked=True),
        "delete_track",
        {"track_id": "v2"},
        rule="track_locked",
    ),
    Case(
        "delete the main track: the next video track becomes main",
        project().video_track("v2"),
        "delete_track",
        {"track_id": "video"},
        layout="text:overlay:Text v2:video:v2",
    ),
    Case(
        "delete an unknown track",
        project(),
        "delete_track",
        {"track_id": "nope"},
        rule="track_not_found",
        field="track_id",
    ),
    Case(
        "move a video track to the bottom makes it main",
        project().video_track("v2"),
        "move_track",
        {"track_id": "v2", "index": 0},
        layout="v2:video:v2 video:video:Main text:overlay:Text",
    ),
    Case(
        "move track index past the end",
        project(),
        "move_track",
        {"track_id": "text", "index": 2},
        rule="index_out_of_range",
    ),
    Case(
        "update a track with no fields",
        project(),
        "update_track",
        {"track_id": "video"},
        rule="nothing_to_change",
    ),
    Case(
        "rename a locked track (allowed)",
        project().track_flags("video", locked=True),
        "update_track",
        {"track_id": "video", "name": "A-roll"},
        layout="video:video:A-roll text:overlay:Text",
    ),
    Case(
        "delete the only overlay track (allowed)",
        project().video_track("v2"),
        "delete_track",
        {"track_id": "text"},
        layout="video:video:Main v2:video:v2",
    ),
    Case(
        "add a clip to an overlay track",
        project().asset(A1),
        "add_clip",
        {"asset_id": "a1", "track_id": "text"},
        rule="track_kind_mismatch",
        field="track_id",
    ),
    Case(
        "add text to a video track",
        project(),
        "add_text",
        {"text": "Hi", "timeline_start_ms": 0, "duration_ms": s(1), "track_id": "video"},
        rule="track_kind_mismatch",
    ),
    Case(
        "add a clip to a locked track",
        project().asset(A1).track_flags("video", locked=True),
        "add_clip",
        {"asset_id": "a1"},
        rule="track_locked",
    ),
    Case(
        "update text on a locked overlay track",
        project().text("t1", "Hi", at=s(0), dur=s(1)).track_flags("text", locked=True),
        "update_text",
        {"text_id": "t1", "text": "Bye"},
        rule="track_locked",
    ),
    Case(
        "move a clip onto an overlay track",
        project().clip("c1", asset=A1),
        "move_clip",
        {"clip_id": "c1", "timeline_start_ms": 0, "track_id": "text"},
        rule="track_kind_mismatch",
    ),
]


@pytest.mark.parametrize("case", CASES, ids=[c.id for c in CASES])
def test_track_operations(case: Case) -> None:
    doc, ctx = case.start.build()
    if case.rule is not None:
        assert_rejected(
            lambda: apply_operation(doc, case.op, case.params, ctx),
            rule=case.rule,
            field=case.field,
            op=case.op,
        )
        return
    result = apply_operation(doc, case.op, case.params, ctx)
    assert layout(result.document) == case.layout


def test_add_text_without_any_overlay_track_is_rejected() -> None:
    doc, ctx = project().build()
    doc = apply_operation(doc, "delete_track", {"track_id": "text"}, ctx).document
    assert_rejected(
        lambda: apply_operation(
            doc, "add_text", {"text": "Hi", "timeline_start_ms": 0, "duration_ms": s(1)}, ctx
        ),
        rule="no_overlay_track",
    )


def test_add_text_defaults_to_the_topmost_overlay_track() -> None:
    doc, ctx = project().overlay_track("o2").build()
    result = apply_operation(
        doc, "add_text", {"text": "Hi", "timeline_start_ms": 0, "duration_ms": s(1)}, ctx
    )
    overlay = result.document.track("o2")
    assert overlay is not None and overlay.kind == "overlay" and len(overlay.items) == 1


def test_append_without_start_uses_the_target_track() -> None:
    doc, ctx = project().clip("c1", asset=A1).video_track("v2").build()
    result = apply_operation(doc, "add_clip", {"asset_id": "a1", "track_id": "v2"}, ctx)
    v2 = result.document.track("v2")
    assert v2 is not None and v2.kind == "video"
    assert v2.clips[0].timeline_start_ms == 0


@pytest.mark.parametrize(
    ("track", "flag"), [("video", "hidden"), ("video", "muted"), ("text", "hidden")]
)
def test_output_flags_on_existing_tracks(track: str, flag: str) -> None:
    document, ctx = project().build()
    result = apply_operation(document, "update_track", {"track_id": track, flag: True}, ctx)
    assert getattr(result.document.track(track), flag) is True
    assert getattr(document.track(track), flag) is False
    assert result.document.duration_ms == document.duration_ms


def test_new_track_and_clip_share_one_operation() -> None:
    document, ctx = project().clip("c1", asset=A1).build()
    result = apply_operation(
        document, "add_clip", {"asset_id": "a1", "new_track": {"kind": "video"}}, ctx
    )
    track, clip = result.document.clip_track(result.created_ids[-1]) or (None, None)
    assert track is not None and track.id == result.created_ids[0]
    assert clip is not None and clip.asset_id == "a1"


def test_cross_track_push_leaves_source_gap() -> None:
    document, ctx = (
        project()
        .clip("c1", asset=A1, at=s(0))
        .clip("c2", asset=A1, at=s(10))
        .video_track("upper")
        .clip("u1", asset=A1, at=s(0))
        .build()
    )
    result = apply_operation(
        document,
        "move_clip",
        {"clip_id": "c1", "track_id": "upper", "timeline_start_ms": s(1), "make_room": True},
        ctx,
    )
    assert [(clip.id, clip.timeline_start_ms) for clip in result.document.main_track.clips] == [
        ("c2", s(10))
    ]
    assert [
        (clip.id, clip.timeline_start_ms) for clip in result.document.video_tracks[1].clips
    ] == [("c1", 0), ("u1", s(10))]
