"""Document invariants, checked after every operation as a bug guard (plan 01 §2.3, 07-a1 §4.2)."""

from collections.abc import Mapping

from app.domain.document import AssetInfo, OverlayTrack, ProjectDocument, VideoTrack
from app.domain.types import AssetId


class InvariantViolation(Exception):
    """A document broke an invariant. Always a bug in an operation, never a user error."""


def _check_video_track(
    track: VideoTrack, min_ms: int, ids: set[str], assets: Mapping[AssetId, AssetInfo]
) -> None:
    previous_end = 0
    previous_start = -1
    for clip in track.clips:
        if clip.id in ids:
            raise InvariantViolation(f"duplicate id {clip.id}")
        ids.add(clip.id)
        if clip.timeline_start_ms < 0 or clip.source_in_ms < 0:
            raise InvariantViolation(f"clip {clip.id} has a negative time")
        if clip.duration_ms < min_ms:
            raise InvariantViolation(f"clip {clip.id} is shorter than one frame")
        if clip.timeline_start_ms < previous_start:
            raise InvariantViolation(f"clips on track {track.id} are not sorted by start")
        if clip.timeline_start_ms < previous_end:
            raise InvariantViolation(f"clip {clip.id} overlaps the previous clip")
        asset = assets.get(clip.asset_id)
        if asset is None:
            raise InvariantViolation(f"clip {clip.id} references unknown asset {clip.asset_id}")
        if clip.source_out_ms > asset.duration_ms:
            raise InvariantViolation(f"clip {clip.id} source range exceeds asset duration")
        previous_start = clip.timeline_start_ms
        previous_end = clip.timeline_end_ms


def _check_overlay_track(track: OverlayTrack, min_ms: int, ids: set[str]) -> None:
    previous_start = -1
    for item in track.items:
        if item.id in ids:
            raise InvariantViolation(f"duplicate id {item.id}")
        ids.add(item.id)
        if item.timeline_start_ms < 0:
            raise InvariantViolation(f"text {item.id} has a negative time")
        if item.duration_ms < min_ms:
            raise InvariantViolation(f"text {item.id} is shorter than one frame")
        if item.timeline_start_ms < previous_start:
            raise InvariantViolation(f"items on track {track.id} are not sorted by start")
        previous_start = item.timeline_start_ms


def validate_document(doc: ProjectDocument, assets: Mapping[AssetId, AssetInfo]) -> None:
    """Raise InvariantViolation if the document is not valid."""
    if not doc.video_tracks:
        raise InvariantViolation("expected at least one video track")
    ids: set[str] = set()
    for track in doc.tracks:
        if track.id in ids:
            raise InvariantViolation(f"duplicate track id {track.id}")
        ids.add(track.id)
    min_ms = doc.min_duration_ms
    for track in doc.tracks:
        if isinstance(track, VideoTrack):
            _check_video_track(track, min_ms, ids, assets)
        else:
            _check_overlay_track(track, min_ms, ids)
