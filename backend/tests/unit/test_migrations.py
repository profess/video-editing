"""Document schema migrations: canonical cases M1-M7 of plans/07-a1 §4.3."""

from typing import Any

import pytest

from app.domain.document import ProjectDocument
from app.domain.migrations import downgrade_v2_to_v1, upgrade_document, upgrade_v1_to_v2

SETTINGS = {"width": 1920, "height": 1080, "fps": 60}
STYLE = {"font_size": 64, "color": "#FFFFFF", "position": "bottom", "background": False}
CLIP = {
    "id": "c1",
    "asset_id": "a1",
    "timeline_start_ms": 0,
    "source_in_ms": 0,
    "source_out_ms": 5000,
}
CLIP2 = {**CLIP, "id": "c2", "timeline_start_ms": 5000}
TEXT = {"id": "t1", "text": "Intro", "timeline_start_ms": 0, "duration_ms": 3000, "style": STYLE}


def v1(video_items: list[Any], text_items: list[Any], text_first: bool = False) -> dict[str, Any]:
    video = {"id": "tv", "kind": "video", "clips": video_items}
    text = {"id": "tt", "kind": "text", "items": text_items}
    return {
        "schema_version": 1,
        "settings": SETTINGS,
        "tracks": [text, video] if text_first else [video, text],
    }


def v2_track(track_id: str, kind: str, name: str, **content: Any) -> dict[str, Any]:
    return {
        "id": track_id,
        "kind": kind,
        "name": name,
        "locked": False,
        "sync_lock": True,
        **content,
    }


@pytest.mark.parametrize(
    ("raw", "expected_tracks"),
    [
        pytest.param(
            v1([CLIP, CLIP2], [TEXT]),
            [
                v2_track("tv", "video", "Main", clips=[CLIP, CLIP2]),
                v2_track("tt", "overlay", "Text", items=[{"kind": "text", **TEXT}]),
            ],
            id="M1 clips and text",
        ),
        pytest.param(
            v1([], []),
            [
                v2_track("tv", "video", "Main", clips=[]),
                v2_track("tt", "overlay", "Text", items=[]),
            ],
            id="M2 empty tracks",
        ),
        pytest.param(
            v1([CLIP], [], text_first=True),
            [
                v2_track("tt", "overlay", "Text", items=[]),
                v2_track("tv", "video", "Main", clips=[CLIP]),
            ],
            id="M3 text listed first keeps its order",
        ),
    ],
)
def test_upgrade_v1_to_v2(raw: dict[str, Any], expected_tracks: list[Any]) -> None:
    before = repr(raw)
    upgraded = upgrade_v1_to_v2(raw)
    assert upgraded == {"schema_version": 2, "settings": SETTINGS, "tracks": expected_tracks}
    assert repr(raw) == before, "the input must not be mutated"
    ProjectDocument.model_validate(upgraded)


def test_m4_current_documents_come_back_unchanged() -> None:
    current = upgrade_v1_to_v2(v1([CLIP], [TEXT]))
    assert upgrade_document(current) is current


@pytest.mark.parametrize("version", [3, None, 0])
def test_m5_unknown_versions_are_refused(version: int | None) -> None:
    raw: dict[str, Any] = {"settings": SETTINGS, "tracks": []}
    if version is not None:
        raw["schema_version"] = version
    with pytest.raises(ValueError, match=str(version)):
        upgrade_document(raw)


@pytest.mark.parametrize(
    "raw",
    [v1([CLIP, CLIP2], [TEXT]), v1([], []), v1([CLIP], [], text_first=True)],
    ids=["M6 clips and text", "M6 empty", "M6 text first"],
)
def test_m6_round_trip(raw: dict[str, Any]) -> None:
    assert downgrade_v2_to_v1(upgrade_v1_to_v2(raw)) == raw


def test_m7_downgrade_keeps_main_and_topmost_overlay() -> None:
    doc = {
        "schema_version": 2,
        "settings": SETTINGS,
        "tracks": [
            v2_track("tv", "video", "Main", clips=[CLIP]),
            v2_track("o1", "overlay", "Low", items=[]),
            v2_track("v2", "video", "B-roll", clips=[CLIP2]),
            v2_track("o2", "overlay", "High", items=[{"kind": "text", **TEXT}]),
        ],
    }
    assert downgrade_v2_to_v1(doc) == {
        "schema_version": 1,
        "settings": SETTINGS,
        "tracks": [
            {"id": "tv", "kind": "video", "clips": [CLIP]},
            {"id": "o2", "kind": "text", "items": [TEXT]},
        ],
    }


def test_v1_documents_are_refused_by_the_model() -> None:
    with pytest.raises(ValueError, match="schema_version"):
        ProjectDocument.model_validate(v1([], []))
