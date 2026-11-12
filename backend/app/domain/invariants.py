"""Document invariants, checked after every operation as a bug guard (plan §2.3)."""

from collections.abc import Mapping

from app.domain.document import AssetInfo, ProjectDocument, TextTrack, VideoTrack
from app.domain.types import AssetId


class InvariantViolation(Exception):
    """A document broke an invariant. Always a bug in an operation, never a user error."""


def validate_document(doc: ProjectDocument, assets: Mapping[AssetId, AssetInfo]) -> None:
    """Raise InvariantViolation if the document is not valid."""
    video = [t for t in doc.tracks if isinstance(t, VideoTrack)]
    text = [t for t in doc.tracks if isinstance(t, TextTrack)]
    if len(video) != 1 or len(text) != 1 or len(doc.tracks) != 2:
        raise InvariantViolation("expected exactly one video track and one text track")

    min_ms = doc.min_duration_ms
    ids: set[str] = {video[0].id, text[0].id}
    if len(ids) != 2:
        raise InvariantViolation("duplicate track id")

    previous_end = 0
    previous_start = -1
    for clip in video[0].clips:
        if clip.id in ids:
            raise InvariantViolation(f"duplicate id {clip.id}")
        ids.add(clip.id)
        if clip.timeline_start_ms < 0 or clip.source_in_ms < 0:
            raise InvariantViolation(f"clip {clip.id} has a negative time")
        if clip.duration_ms < min_ms:
            raise InvariantViolation(f"clip {clip.id} is shorter than one frame")
        if clip.timeline_start_ms < previous_start:
            raise InvariantViolation("clips are not sorted by start")
        if clip.timeline_start_ms < previous_end:
            raise InvariantViolation(f"clip {clip.id} overlaps the previous clip")
        asset = assets.get(clip.asset_id)
        if asset is None:
            raise InvariantViolation(f"clip {clip.id} references unknown asset {clip.asset_id}")
        if clip.source_out_ms > asset.duration_ms:
            raise InvariantViolation(f"clip {clip.id} source range exceeds asset duration")
        previous_start = clip.timeline_start_ms
        previous_end = clip.timeline_end_ms

    previous_start = -1
    for item in text[0].items:
        if item.id in ids:
            raise InvariantViolation(f"duplicate id {item.id}")
        ids.add(item.id)
        if item.timeline_start_ms < 0:
            raise InvariantViolation(f"text {item.id} has a negative time")
        if item.duration_ms < min_ms:
            raise InvariantViolation(f"text {item.id} is shorter than one frame")
        if item.timeline_start_ms < previous_start:
            raise InvariantViolation("text items are not sorted by start")
        previous_start = item.timeline_start_ms
