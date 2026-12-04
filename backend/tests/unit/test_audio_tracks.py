"""Audio tracks and audio-only assets in the operations (plans/07-a2 §2.1)."""

from typing import Any

import pytest

from app.domain.invariants import InvariantViolation, validate_document
from app.operations import apply_operation
from app.operations.registry import REGISTRY, parse_params
from tests.support.assertions import assert_no_overlaps, assert_rejected, assert_tracks
from tests.support.dsl import ProjectBuilder, a, project, s

V = a("v", s(10))  # video with sound
SILENT = a("silent", s(10), has_audio=False)
M = a("m", s(20), has_video=False)  # audio only


def studio() -> ProjectBuilder:
    """Main track [c1 0-10 v], an audio track `au` with [m1 0-5 m]."""
    return (
        project()
        .clip("c1", asset=V)
        .asset(SILENT)
        .audio_track("au")
        .clip("m1", asset=M, src=(0, s(5)))
    )


def run(builder: ProjectBuilder, op: str, **params: Any) -> Any:
    doc, ctx = builder.build()
    return apply_operation(doc, op, parse_params(REGISTRY[op], params), ctx)


@pytest.mark.parametrize(
    ("params", "expected"),
    [
        ({"asset_id": "m", "track_id": "au"}, "[m1 0s-5s m@0s] [n1 5s-25s m@0s]"),
        (
            {"asset_id": "v", "track_id": "au", "timeline_start_ms": s(6)},
            "[m1 0s-5s m@0s] [gap 5s-6s] [n1 6s-16s v@0s]",
        ),
    ],
    ids=["audio-only asset appended", "a video asset's sound on an audio track"],
)
def test_add_clip_to_an_audio_track(params: dict[str, Any], expected: str) -> None:
    result = run(studio(), "add_clip", **params)
    assert_tracks(result.document, {"au": expected})
    assert result.document.track("au").clips[-1].__class__.__name__ == "AudioClip"


@pytest.mark.parametrize(
    ("op", "params", "rule"),
    [
        ("add_clip", {"asset_id": "m"}, "asset_has_no_video"),
        ("add_clip", {"asset_id": "silent", "track_id": "au"}, "asset_has_no_audio"),
        ("add_clip", {"asset_id": "m", "track_id": "text"}, "track_kind_mismatch"),
        (
            "move_clip",
            {"clip_id": "m1", "timeline_start_ms": s(20), "track_id": "video"},
            "track_kind_mismatch",
        ),
        (
            "move_clip",
            {"clip_id": "c1", "timeline_start_ms": s(20), "track_id": "au"},
            "track_kind_mismatch",
        ),
    ],
    ids=[
        "audio-only on video",
        "silent on audio",
        "onto overlay",
        "audio to video",
        "video to audio",
    ],
)
def test_audio_rules(op: str, params: dict[str, Any], rule: str) -> None:
    assert_rejected(lambda: run(studio(), op, **params), rule=rule)


def test_split_trim_delete_and_move_an_audio_clip() -> None:
    doc, ctx = studio().audio_track("au2").build()
    for op, params in [
        ("split_clip", {"clip_id": "m1", "at_ms": s(2)}),
        ("trim_clip", {"clip_id": "n1", "source_out_ms": s(4)}),
        ("move_clip", {"clip_id": "m1", "timeline_start_ms": s(1), "track_id": "au2"}),
    ]:
        doc = apply_operation(doc, op, parse_params(REGISTRY[op], params), ctx).document
    assert_tracks(doc, {"au": "[gap 0s-2s] [n1 2s-4s m@2s]", "au2": "[gap 0s-1s] [m1 1s-3s m@0s]"})
    doc = apply_operation(
        doc, "delete_clip", parse_params(REGISTRY["delete_clip"], {"clip_id": "n1"}), ctx
    ).document
    assert_tracks(doc, {"au": ""})
    assert_no_overlaps(doc)


def test_add_track_audio_goes_on_top_with_a_default_name() -> None:
    result = run(studio(), "add_track", kind="audio")
    track = result.document.tracks[-1]
    assert (track.kind, track.name, track.id) == ("audio", "Audio 2", "n1")


def test_deleting_a_non_empty_audio_track_needs_force() -> None:
    assert_rejected(lambda: run(studio(), "delete_track", track_id="au"), rule="track_not_empty")
    assert run(studio(), "delete_track", track_id="au", force=True).document.track("au") is None


def test_duration_counts_audio_clips() -> None:
    doc = studio().clip("m2", asset=M, src=(0, s(3)), at=s(30)).document()
    assert doc.duration_ms == s(33)


@pytest.mark.parametrize(
    ("builder", "message"),
    [
        (project().clip("c1", asset=M), "on a video track has no video"),
        (project().audio_track("au").clip("m1", asset=SILENT), "on an audio track has no audio"),
    ],
    ids=["audio-only clip on video", "silent clip on audio"],
)
def test_invariants_guard_track_kinds(builder: ProjectBuilder, message: str) -> None:
    doc, ctx = builder.build()
    with pytest.raises(InvariantViolation, match=message):
        validate_document(doc, ctx.assets)
