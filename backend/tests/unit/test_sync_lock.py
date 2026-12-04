"""Sync-lock ripple across tracks: the canonical cases S1-S16 of plans/07-a1 §4.6, and S17-S22
with an audio track (plans/07-a2 §4.4).

Tracks: `video` (main), `text` (overlay), `v2` (a second video track, on top). Unless a
case says otherwise, the main track is [c1 0-10] [c2 10-20] [c3 20-30].
"""

from collections.abc import Callable
from dataclasses import dataclass, field
from typing import Any

import pytest

from app.operations import apply_operation
from tests.support.assertions import assert_no_overlaps, assert_rejected, assert_tracks
from tests.support.dsl import ProjectBuilder, a, project, s

A1, A2, A3 = a("a1", s(10)), a("a2", s(20)), a("a3", s(10))
B = a("b", s(30))
D = a("d", s(4))

MAIN = "[c1 0s-10s a1@0s] [c2 10s-20s a2@0s] [c3 20s-30s a3@0s]"
MAIN_WITHOUT_C2 = "[c1 0s-10s a1@0s] [c3 10s-20s a3@0s]"
MAIN_AFTER_CUT = "[c1 0s-10s a1@0s] [c2 10s-12s a2@0s] [n1 12s-18s a2@4s] [c3 18s-28s a3@0s]"


def base() -> ProjectBuilder:
    return (
        project()
        .clip("c1", asset=A1)
        .clip("c2", asset=A2, src=(s(0), s(10)))
        .clip("c3", asset=A3)
        .video_track("v2")
    )


M = a("m", s(30), has_video=False)


def music(*clips: tuple[str, float, float], **flags: Any) -> ProjectBuilder:
    """base() plus an audio track `au` with clips (id, start s, end s) from audio-only asset
    `m`; flags go to `au`."""
    builder = base().audio_track("au")
    for clip_id, start, end in clips:
        builder.clip(clip_id, asset=M, src=(s(0), s(end - start)), at=s(start))
    if flags:
        builder.track_flags("au", **flags)
    return builder


def broll(*clips: tuple[str, float, float], **flags: Any) -> ProjectBuilder:
    """base() plus v2 clips (id, start s, end s) from asset `b`; flags go to v2."""
    builder = base()
    for clip_id, start, end in clips:
        builder.clip(clip_id, asset=B, src=(s(0), s(end - start)), at=s(start))
    if flags:
        builder.track_flags("v2", **flags)
    return builder


@dataclass
class Case:
    id: str
    start: ProjectBuilder
    op: str
    params: dict[str, Any]
    expected: dict[str, str] = field(default_factory=dict)
    rule: str | None = None


def with_flags(builder: ProjectBuilder, track: str, **flags: bool) -> ProjectBuilder:
    return builder.track_flags(track, **flags)


def texts(builder: ProjectBuilder) -> ProjectBuilder:
    return builder.text("t1", "One", at=s(15), dur=s(2)).text("t2", "Two", at=s(22), dur=s(2))


CASES = [
    Case(
        "S1 sync-locked track after the edit moves left",
        broll(("b1", 25, 28)),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"video": MAIN_WITHOUT_C2, "v2": "[gap 0s-15s] [b1 15s-18s b@0s]"},
    ),
    Case(
        "S2 clip inside the closed range blocks the ripple",
        broll(("b1", 12, 15)),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        rule="ripple_blocked",
    ),
    Case(
        "S3 track without sync-lock neither moves nor blocks",
        broll(("b1", 12, 15), sync_lock=False),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"video": MAIN_WITHOUT_C2, "v2": "[gap 0s-12s] [b1 12s-15s b@0s]"},
    ),
    Case(
        "S4 locked track neither moves nor blocks",
        broll(("b1", 12, 15), locked=True),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"video": MAIN_WITHOUT_C2, "v2": "[gap 0s-12s] [b1 12s-15s b@0s]"},
    ),
    Case(
        "S5 text after the edit point moves, text before it stays",
        texts(base()),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"text": '[t2 12s-14s "Two" bottom] [t1 15s-17s "One" bottom]'},
    ),
    Case(
        "S6 text track without sync-lock stays",
        with_flags(texts(base()), "text", sync_lock=False),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"text": '[t1 15s-17s "One" bottom] [t2 22s-24s "Two" bottom]'},
    ),
    Case(
        "S7 positive ripple: clips spanning the point stay, later ones move right",
        broll(("b1", 18, 22), ("b2", 26, 27)),
        "trim_clip",
        {"clip_id": "c2", "source_out_ms": s(15), "ripple": True},
        {
            "video": "[c1 0s-10s a1@0s] [c2 10s-25s a2@0s] [c3 25s-35s a3@0s]",
            "v2": "[gap 0s-18s] [b1 18s-22s b@0s] [gap 22s-31s] [b2 31s-32s b@0s]",
        },
    ),
    Case(
        "S8 ripple on v2 is blocked by the sync-locked main track",
        broll(("b1", 10, 15), ("b2", 20, 22)),
        "delete_clip",
        {"clip_id": "b1", "ripple": True},
        rule="ripple_blocked",
    ),
    Case(
        "S8b with main sync-lock off, only v2 closes",
        with_flags(broll(("b1", 10, 15), ("b2", 20, 22)), "video", sync_lock=False),
        "delete_clip",
        {"clip_id": "b1", "ripple": True},
        {"video": MAIN, "v2": "[gap 0s-15s] [b2 15s-17s b@0s]"},
    ),
    Case(
        "S9 the edited track moves even with its own sync-lock off",
        with_flags(
            broll(("b1", 10, 15), ("b2", 20, 22), sync_lock=False), "video", sync_lock=False
        ),
        "delete_clip",
        {"clip_id": "b1", "ripple": True},
        {"video": MAIN, "v2": "[gap 0s-15s] [b2 15s-17s b@0s]"},
    ),
    Case(
        "S10 remove_ranges cuts every sync-locked video track",
        broll(("b1", 11, 16)),
        "remove_ranges",
        {"ranges": [{"start_ms": s(12), "end_ms": s(14)}]},
        {"video": MAIN_AFTER_CUT, "v2": "[gap 0s-11s] [b1 11s-12s b@0s] [n2 12s-14s b@3s]"},
    ),
    Case(
        "S11 remove_ranges on v2 only is blocked by the main track",
        broll(("b1", 11, 16)),
        "remove_ranges",
        {"ranges": [{"start_ms": s(12), "end_ms": s(14)}], "track_id": "v2"},
        rule="ripple_blocked",
    ),
    Case(
        "S11b remove_ranges on v2 only without ripple leaves a gap",
        broll(("b1", 11, 16)),
        "remove_ranges",
        {"ranges": [{"start_ms": s(12), "end_ms": s(14)}], "track_id": "v2", "ripple": False},
        {
            "video": MAIN,
            "v2": "[gap 0s-11s] [b1 11s-12s b@0s] [gap 12s-14s] [n1 14s-16s b@3s]",
        },
    ),
    Case(
        "S12 a locked track is neither cut nor moved",
        broll(("b1", 11, 16), locked=True),
        "remove_ranges",
        {"ranges": [{"start_ms": s(12), "end_ms": s(14)}]},
        {"video": MAIN_AFTER_CUT, "v2": "[gap 0s-11s] [b1 11s-16s b@0s]"},
    ),
    Case(
        "S13 make-room reorder is blocked when its closed slot hits v2",
        broll(("b1", 12, 15)),
        "move_clip",
        {"clip_id": "c2", "timeline_start_ms": 0, "make_room": True},
        rule="ripple_blocked",
    ),
    Case(
        "S14 make-room insert on v2 pushes the sync-locked main track",
        broll(("b1", 0, 5)).asset(D),
        "add_clip",
        {"asset_id": "d", "timeline_start_ms": s(4), "make_room": True, "track_id": "v2"},
        {
            "video": "[c1 0s-10s a1@0s] [gap 10s-14s] [c2 14s-24s a2@0s] [c3 24s-34s a3@0s]",
            "v2": "[b1 0s-5s b@0s] [n1 5s-9s d@0s]",
        },
    ),
    Case(
        "S15 editing a locked track is rejected",
        broll(("b1", 0, 5), locked=True),
        "delete_clip",
        {"clip_id": "b1"},
        rule="track_locked",
    ),
    Case(
        "S16 move a clip to another track",
        broll(("b1", 0, 5)),
        "move_clip",
        {"clip_id": "b1", "timeline_start_ms": s(40), "track_id": "video"},
        {"video": MAIN + " [gap 30s-40s] [b1 40s-45s b@0s]", "v2": ""},
    ),
    Case(
        "S17 ripple delete on main moves a sync-locked audio track",
        music(("m1", 25, 28)),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"video": MAIN_WITHOUT_C2, "au": "[gap 0s-15s] [m1 15s-18s m@0s]"},
    ),
    Case(
        "S18 an audio track with sync-lock off stays",
        music(("m1", 25, 28), sync_lock=False),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"video": MAIN_WITHOUT_C2, "au": "[gap 0s-25s] [m1 25s-28s m@0s]"},
    ),
    Case(
        "S19 an audio clip inside the closed range blocks the ripple",
        music(("m1", 12, 15)),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        rule="ripple_blocked",
    ),
    Case(
        "S20 a locked audio track never moves",
        music(("m1", 12, 15), locked=True),
        "delete_clip",
        {"clip_id": "c2", "ripple": True},
        {"video": MAIN_WITHOUT_C2, "au": "[gap 0s-12s] [m1 12s-15s m@0s]"},
    ),
    Case(
        "S21 remove_ranges without track_id cuts the audio track",
        music(("m1", 11, 16)),
        "remove_ranges",
        {"ranges": [{"start_ms": s(12), "end_ms": s(14)}]},
        {"video": MAIN_AFTER_CUT, "au": "[gap 0s-11s] [m1 11s-12s m@0s] [n2 12s-14s m@3s]"},
    ),
    Case(
        "S22 remove_ranges on main only is blocked by an audio clip",
        music(("m1", 11, 16)),
        "remove_ranges",
        {"ranges": [{"start_ms": s(12), "end_ms": s(14)}], "track_id": "video"},
        rule="ripple_blocked",
    ),
]


@pytest.mark.parametrize("case", CASES, ids=[c.id for c in CASES])
def test_sync_lock(case: Case) -> None:
    doc, ctx = case.start.build()
    action: Callable[[], Any] = lambda: apply_operation(doc, case.op, case.params, ctx)  # noqa: E731
    if case.rule is not None:
        assert_rejected(action, rule=case.rule, op=case.op)
        return
    result = action()
    assert_tracks(result.document, case.expected)
    assert_no_overlaps(result.document)


def test_ripple_blocked_names_the_track_and_clip() -> None:
    doc, ctx = broll(("b1", 12, 15)).build()
    err = assert_rejected(
        lambda: apply_operation(doc, "delete_clip", {"clip_id": "c2", "ripple": True}, ctx),
        rule="ripple_blocked",
    )
    assert "'v2'" in err.message and "b1" in err.message and "remove_ranges" in err.message
