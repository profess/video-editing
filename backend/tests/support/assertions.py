"""Domain-specific assertions. Failures print timelines in the readable notation."""

import itertools
import re
from collections.abc import Callable
from typing import Any

import pytest

from app.domain.document import ProjectDocument
from app.domain.notation import format_text, format_timeline, format_track, format_video
from app.operations.registry import OperationError


def _normalize(text: str) -> str:
    return re.sub(r"\s+", " ", text.replace("–", "-")).strip()


def assert_timeline(
    doc: ProjectDocument, video: str | None = None, *, text: str | None = None
) -> None:
    """Compare tracks against the notation, e.g.
    assert_timeline(doc, "[c1 0s-10s a1@0s] [gap 10s-15s]", text='[t1 0s-3s "Intro" bottom]').
    Whitespace and en/hyphen dashes are normalized. Omitted tracks are not checked."""
    if video is not None and _normalize(format_video(doc)) != _normalize(video):
        pytest.fail(
            f"video track differs\n  expected: {_normalize(video)}\n"
            f"  actual:   {format_video(doc)}\n\nfull timeline:\n{format_timeline(doc)}"
        )
    if text is not None and _normalize(format_text(doc)) != _normalize(text):
        pytest.fail(
            f"text track differs\n  expected: {_normalize(text)}\n"
            f"  actual:   {format_text(doc)}\n\nfull timeline:\n{format_timeline(doc)}"
        )


def assert_tracks(doc: ProjectDocument, expected: dict[str, str]) -> None:
    """Compare tracks by id against the notation, e.g.
    assert_tracks(doc, {"video": "[c1 0s-10s a1@0s]", "v2": "[gap 0s-5s] [b1 5s-8s b@0s]"}).
    Tracks not named are not checked."""
    for track_id, notation in expected.items():
        track = doc.track(track_id)
        if track is None:
            pytest.fail(f"no track {track_id}\n\nfull timeline:\n{format_timeline(doc)}")
        if _normalize(format_track(track)) != _normalize(notation):
            pytest.fail(
                f"track {track_id} differs\n  expected: {_normalize(notation)}\n"
                f"  actual:   {format_track(track)}\n\nfull timeline:\n{format_timeline(doc)}"
            )


def assert_no_overlaps(doc: ProjectDocument) -> None:
    for track in doc.video_tracks:
        for left, right in itertools.pairwise(track.clips):
            if left.timeline_end_ms > right.timeline_start_ms:
                pytest.fail(f"{left.id} overlaps {right.id}\n{format_timeline(doc)}")


def assert_rejected(
    action: Callable[[], Any], *, rule: str, field: str | None = None, op: str | None = None
) -> OperationError:
    """Run `action` and assert it raises OperationError with the given rule (and field/op)."""
    try:
        action()
    except OperationError as err:
        detail = f"got rule={err.rule} field={err.field} op={err.op}: {err.message}"
        assert err.rule == rule, f"expected rule={rule}; {detail}"
        if field is not None:
            assert err.field == field, f"expected field={field}; {detail}"
        if op is not None:
            assert err.op == op, f"expected op={op}; {detail}"
        return err
    pytest.fail(f"expected OperationError(rule={rule}) but the operation succeeded")
