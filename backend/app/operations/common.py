"""Helpers shared by operations: lookups, overlap checks, and the ripple (sync-lock) rule."""

from app.domain.document import ProjectDocument, TextItem, VideoClip
from app.domain.types import Ms
from app.operations.registry import OperationError


def find_clip(doc: ProjectDocument, op: str, clip_id: str) -> VideoClip:
    for clip in doc.video_track.clips:
        if clip.id == clip_id:
            return clip
    raise OperationError(op, "clip_not_found", f"no clip with id {clip_id}", field="clip_id")


def find_text(doc: ProjectDocument, op: str, text_id: str) -> TextItem:
    for item in doc.text_track.items:
        if item.id == text_id:
            return item
    raise OperationError(op, "text_not_found", f"no text item with id {text_id}", field="text_id")


def check_overlap(doc: ProjectDocument, op: str, clip: VideoClip, field: str) -> None:
    """Reject if `clip` overlaps any other clip on the video track."""
    for other in doc.video_track.clips:
        if other.id == clip.id:
            continue
        if (
            clip.timeline_start_ms < other.timeline_end_ms
            and other.timeline_start_ms < clip.timeline_end_ms
        ):
            raise OperationError(
                op,
                "overlap",
                f"clip would overlap clip {other.id} "
                f"({other.timeline_start_ms}-{other.timeline_end_ms} ms)",
                field=field,
            )


def check_not_negative(op: str, value: int, field: str) -> None:
    if value < 0:
        raise OperationError(op, "negative_time", f"{field} must be >= 0", field=field)


def check_min_duration(doc: ProjectDocument, op: str, duration: int, field: str) -> None:
    if duration < doc.min_duration_ms:
        raise OperationError(
            op,
            "too_short",
            f"duration {duration} ms is shorter than one frame ({doc.min_duration_ms} ms)",
            field=field,
        )


def ripple(doc: ProjectDocument, at_ms: int, delta_ms: int) -> None:
    """Simple sync-lock (plan §3.2): shift every video clip and text item starting at or
    after `at_ms` by `delta_ms`. Items starting before `at_ms` never move."""
    if delta_ms == 0:
        return
    for clip in doc.video_track.clips:
        if clip.timeline_start_ms >= at_ms:
            clip.timeline_start_ms = Ms(clip.timeline_start_ms + delta_ms)
    for item in doc.text_track.items:
        if item.timeline_start_ms >= at_ms:
            item.timeline_start_ms = Ms(item.timeline_start_ms + delta_ms)
