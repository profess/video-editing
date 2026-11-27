"""Domain model, invariants, notation, and the test-support DSL itself."""

import pytest
from pydantic import ValidationError

from app.domain.document import ProjectSettings, VideoClip
from app.domain.invariants import InvariantViolation, validate_document
from app.domain.notation import format_time, format_timeline
from app.domain.types import AssetId, ClipId, Ms
from tests.support.assertions import assert_timeline
from tests.support.dsl import a, mmss, project, s


@pytest.mark.parametrize(
    "value, expected",
    [
        (0, "0s"),
        (10000, "10s"),
        (10500, "10.5s"),
        (16, "0.016s"),
        (62_250, "62.25s"),
        (-1000, "-1s"),
    ],
)
def test_format_time(value: int, expected: str) -> None:
    assert format_time(value) == expected


@pytest.mark.parametrize(
    "helper, expected",
    [(s(10), 10000), (s(0.5), 500), (mmss("0:12"), 12000), (mmss("1:02.5"), 62500)],
)
def test_time_helpers(helper: Ms, expected: int) -> None:
    assert helper == expected


@pytest.mark.parametrize(
    "settings",
    [
        {},
        {"fps": 24},
        {"fps": 240},
        {"width": 3840, "height": 2160, "fps": 60},
        {"width": 1080, "height": 1920, "fps": 30},
    ],
)
def test_valid_settings(settings: dict[str, int]) -> None:
    ProjectSettings(**settings)


@pytest.mark.parametrize(
    "settings, message",
    [
        ({"fps": 23}, "greater than or equal"),
        ({"fps": 241}, "less than or equal"),
        ({"width": 1921}, "even"),
        ({"width": 3840, "height": 2160, "fps": 120}, "settings_too_heavy"),
        ({"width": 4000}, "less than or equal"),
    ],
)
def test_invalid_settings(settings: dict[str, int], message: str) -> None:
    with pytest.raises(ValidationError, match=message):
        ProjectSettings(**settings)


def test_document_duration_includes_text_past_video_end() -> None:
    doc = project().clip("c1", asset=a("a1", s(10))).text("t", "end", at=s(9), dur=s(5)).document()
    assert doc.duration_ms == s(14)


def test_notation_shows_gaps_sources_and_text() -> None:
    doc = (
        project()
        .clip("c1", asset=a("a1", s(15)), src=(s(5), s(15)))
        .gap(s(5))
        .clip("c2", asset=a("a2", s(20)))
        .text("t1", 'Say "hi"', at=s(0), dur=s(3), position="top")
        .document()
    )
    assert format_timeline(doc) == (
        "video: [c1 0s-10s a1@5s] [gap 10s-15s] [c2 15s-35s a2@0s]\n"
        'text: [t1 0s-3s "Say \\"hi\\"" top]'
    )


def test_builder_places_clips_sequentially_and_at_explicit_times() -> None:
    doc = (
        project()
        .clip("c1", asset=a("a1", s(5)))
        .clip("c2", asset=a("a2", s(5)), at=s(20))
        .document()
    )
    assert_timeline(doc, "[c1 0s-5s a1@0s] [gap 5s-20s] [c2 20s-25s a2@0s]")


def test_builder_context_yields_predictable_ids() -> None:
    _, ctx = project().build()
    assert [ctx.new_id(), ctx.new_id()] == ["n1", "n2"]


def test_assert_timeline_reports_differences() -> None:
    doc = project().clip("c1", asset=a("a1", s(5))).document()
    with pytest.raises(pytest.fail.Exception, match="expected: \\[c1 0s-6s"):
        assert_timeline(doc, "[c1 0s-6s a1@0s]")


def _clip(clip_id: str, start: int, end: int, asset: str = "a1") -> VideoClip:
    return VideoClip(
        id=ClipId(clip_id),
        asset_id=AssetId(asset),
        timeline_start_ms=Ms(start),
        source_in_ms=Ms(0),
        source_out_ms=Ms(end - start),
    )


@pytest.mark.parametrize(
    "clips, message",
    [
        ([_clip("c1", 0, 5000), _clip("c2", 4000, 8000)], "overlaps"),
        ([_clip("c1", 0, 5000), _clip("c1", 5000, 8000)], "duplicate"),
        ([_clip("c1", 0, 5000, asset="zz")], "unknown asset"),
        ([_clip("c1", 0, 11000)], "exceeds asset duration"),
        ([_clip("c1", 0, 10)], "shorter than one frame"),
        ([_clip("c2", 5000, 8000), _clip("c1", 0, 5000)], "not sorted"),
    ],
)
def test_invariant_violations(clips: list[VideoClip], message: str) -> None:
    builder = project().asset(a("a1", s(10)))
    doc = builder.document()
    doc.main_track.clips = clips
    with pytest.raises(InvariantViolation, match=message):
        validate_document(doc, builder.assets)


def test_builder_tracks_stack_in_declaration_order_and_take_their_own_clips() -> None:
    doc = (
        project()
        .clip("c1", asset=a("a1", s(5)))
        .video_track("v2", sync_lock=False)
        .clip("b1", asset=a("b", s(3)))
        .overlay_track("o2")
        .text("t1", "Hi", at=s(0), dur=s(1))
        .track_flags("video", locked=True)
        .document()
    )
    assert [(t.id, t.kind) for t in doc.tracks] == [
        ("video", "video"),
        ("text", "overlay"),
        ("v2", "video"),
        ("o2", "overlay"),
    ]
    assert doc.main_track.id == "video" and doc.main_track.locked
    v2 = doc.track("v2")
    assert v2 is not None and v2.kind == "video" and not v2.sync_lock
    assert [c.id for c in v2.clips] == ["b1"]
    assert doc.default_overlay_track is not None and doc.default_overlay_track.id == "o2"
    assert format_timeline(doc) == (
        'video: [c1 0s-5s a1@0s]\ntext:\nv2: [b1 0s-3s b@0s]\no2: [t1 0s-1s "Hi" bottom]'
    )


def test_main_track_is_the_first_video_track_in_list_order() -> None:
    doc = project().video_track("v0", index=0).document()
    assert doc.main_track.id == "v0"


def test_duration_covers_every_track() -> None:
    doc = project().video_track("v2").clip("b1", asset=a("b", s(3)), at=s(40)).document()
    assert doc.duration_ms == s(43)


@pytest.mark.parametrize(
    "mutate, message",
    [
        (
            lambda doc: doc.tracks.__setitem__(slice(None), doc.overlay_tracks),
            "at least one video track",
        ),
        (lambda doc: setattr(doc.tracks[1], "id", "video"), "duplicate track id"),
        (
            lambda doc: doc.video_tracks[1].clips.append(_clip("c1", 0, 1000)),
            "duplicate id c1",
        ),
    ],
    ids=["no video track", "duplicate track id", "clip id shared across tracks"],
)
def test_multi_track_invariant_violations(mutate: object, message: str) -> None:
    builder = project().clip("c1", asset=a("a1", s(10))).video_track("v2")
    doc = builder.document()
    mutate(doc)  # type: ignore[operator]
    with pytest.raises(InvariantViolation, match=message):
        validate_document(doc, builder.assets)
