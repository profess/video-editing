"""Track operations and track-aware placement rules (plans/07-a1 §4.6). The table of track
operations is shared JSON in cases/operations/tracks.json (run by test_operation_cases.py);
this file keeps what the case format can't express."""

import pytest

from app.operations import apply_operation
from tests.support.assertions import assert_rejected
from tests.support.dsl import a, project, s

A1 = a("a1", s(10))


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
