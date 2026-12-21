"""The `remove_ranges` operation (plans/03 §4.14). Docstrings are the agent's tool description.

Cuts many timeline ranges in one validated step, so "cut the silences" or "remove the ums"
is one tool call instead of two splits and a delete per range.
"""

from pydantic import BaseModel, Field, model_validator

from app.domain.document import AnyClip, ClipTrack, ProjectDocument
from app.domain.types import ClipId, Ms, TrackId
from app.operations.common import check_unlocked, clip_track_for, clips_of, ripple
from app.operations.registry import EditContext, OperationError, OperationResult, operation

MAX_RANGES = 500


class TimeRange(BaseModel):
    start_ms: Ms = Field(ge=0, description="Timeline start (ms), inclusive.")
    end_ms: Ms = Field(description="Timeline end (ms), exclusive; greater than start_ms.")

    @model_validator(mode="after")
    def _ordered(self) -> "TimeRange":
        if self.end_ms <= self.start_ms:
            raise ValueError("end_ms must be greater than start_ms")
        return self


class RemoveRangesParams(BaseModel):
    """Remove one or more time ranges of the timeline in a single step. Clips are trimmed or
    split at the range edges and the video inside each range is removed. Without track_id
    the ranges are cut from the main track and from every sync-locked video track, so the
    time disappears from the whole timeline. With ripple=true (default) the timeline closes
    up: everything starting at or after a range's end moves left by the range's length (text
    that starts inside a range stays where it is). All ranges are timeline times of the
    project as it is before this call; overlapping or touching ranges are merged. Use it for
    cutting silences, filler words, or any list of time ranges."""

    ranges: list[TimeRange] = Field(
        min_length=1, max_length=MAX_RANGES, description="Timeline ranges to remove."
    )
    ripple: bool = Field(default=True, description="Close the gaps left by the removed ranges.")
    track_id: TrackId | None = Field(
        default=None,
        description=(
            "Cut only this video track. Omit to cut the main track and every sync-locked "
            "video track."
        ),
    )


def merge_ranges(ranges: list[tuple[int, int]], min_gap_ms: int) -> list[tuple[int, int]]:
    """Sort ranges and merge those that overlap, touch, or are less than `min_gap_ms` apart.
    With one frame as the gap, no piece shorter than a frame is left between two ranges."""
    merged: list[tuple[int, int]] = []
    for start, end in sorted(ranges):
        if merged and (start <= merged[-1][1] or start - merged[-1][1] < min_gap_ms):
            merged[-1] = (merged[-1][0], max(merged[-1][1], end))
        else:
            merged.append((start, end))
    return merged


def snap_to_clips(
    doc: ProjectDocument, tracks: list[ClipTrack], start: int, end: int
) -> tuple[int, int]:
    """Widen a range edge that falls less than one frame inside a clip on any of `tracks` to
    that clip's edge, repeating until no edge moves, so no piece shorter than a frame is ever
    left behind."""
    min_ms = doc.min_duration_ms
    while True:
        before = (start, end)
        for track in tracks:
            for clip in track.clips:
                c_start, c_end = clip.timeline_start_ms, clip.timeline_end_ms
                if c_start < start < c_end and start - c_start < min_ms:
                    start = c_start
                if c_start < end < c_end and c_end - end < min_ms:
                    end = c_end
        if (start, end) == before:
            return start, end


def _cut(track: ClipTrack, start: int, end: int, ctx: EditContext) -> list[str]:
    """Remove [start, end) from one track without moving anything. Returns new ids (only a
    clip split in two gets one: its right piece)."""
    created: list[str] = []
    kept: list[AnyClip] = []
    for clip in track.clips:
        c_start, c_end = clip.timeline_start_ms, clip.timeline_end_ms
        if c_end <= start or c_start >= end:
            kept.append(clip)
            continue
        if c_start < start:
            left = clip.model_copy()
            left.source_out_ms = Ms(clip.source_in_ms + (start - c_start))
            kept.append(left)
        if c_end > end:
            split = c_start < start
            right = clip.model_copy(
                update={
                    "id": ClipId(ctx.new_id()) if split else clip.id,
                    "timeline_start_ms": Ms(end),
                    "source_in_ms": Ms(clip.source_in_ms + (end - c_start)),
                }
            )
            kept.append(right)
            if split:
                created.append(right.id)
    clips_of(track)[:] = kept
    return created


def target_tracks(doc: ProjectDocument, op: str, track_id: TrackId | None) -> list[ClipTrack]:
    """The given video or audio track, or the main track plus every unlocked sync-locked video
    and audio track (plans/07-a2)."""
    if track_id is not None:
        track = clip_track_for(doc, op, track_id, None)
        check_unlocked(op, track)
        return [track]
    main = doc.main_track
    check_unlocked(op, main)
    return [t for t in doc.clip_tracks if t is main or (t.sync_lock and not t.locked)]


@operation("remove_ranges", RemoveRangesParams)
def remove_ranges(doc: ProjectDocument, p: RemoveRangesParams, ctx: EditContext) -> OperationResult:
    op = "remove_ranges"
    targets = target_tracks(doc, op, p.track_id)
    snapped = [snap_to_clips(doc, targets, r.start_ms, r.end_ms) for r in p.ranges]
    merged = merge_ranges(snapped, doc.min_duration_ms)
    if all(start >= doc.duration_ms for start, _ in merged):
        raise OperationError(
            op,
            "nothing_to_remove",
            f"every range starts at or after the end of the project ({doc.duration_ms} ms)",
            "ranges",
        )
    edited = {t.id for t in targets}
    created: list[str] = []
    shift = 0  # how far earlier ranges have already moved later content left
    for start, end in merged:  # left to right, so new ids follow timeline order
        start, end = start - shift, end - shift
        for track in targets:  # list order within one range
            created += _cut(track, start, end, ctx)
        if p.ripple:
            ripple(doc, op, edited, end, -(end - start))
            shift += end - start
    return OperationResult(doc, created)
