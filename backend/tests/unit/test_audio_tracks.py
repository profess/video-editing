"""Audio tracks and audio-only assets in the operations (plans/07-a2 §2.1). The placement and
rule table is shared JSON in cases/operations/audio_tracks.json (run by
test_operation_cases.py); this file keeps what the case format can't express."""

from typing import Any

import pytest

from app.domain.invariants import InvariantViolation, validate_document
from app.operations import apply_operation
from app.operations.registry import REGISTRY, parse_params
from tests.support.assertions import assert_rejected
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
