"""Helpers shared by operations: lookups, lock and overlap checks, and the sync-lock ripple."""

from collections.abc import Collection
from typing import Literal, cast

from app.domain.document import (
    AnyClip,
    AnyTrack,
    ClipTrack,
    OverlayTrack,
    ProjectDocument,
    TextItem,
    VideoTrack,
)
from app.domain.types import Ms, TrackId
from app.operations.registry import OperationError


def find_clip(doc: ProjectDocument, op: str, clip_id: str) -> tuple[ClipTrack, AnyClip]:
    found = doc.clip_track(clip_id)
    if found is None:
        raise OperationError(op, "clip_not_found", f"no clip with id {clip_id}", field="clip_id")
    return found


def find_text(doc: ProjectDocument, op: str, text_id: str) -> tuple[OverlayTrack, TextItem]:
    found = doc.text_track_of(text_id)
    if found is None:
        raise OperationError(
            op, "text_not_found", f"no text item with id {text_id}", field="text_id"
        )
    return found


def find_track(doc: ProjectDocument, op: str, track_id: str) -> AnyTrack:
    track = doc.track(track_id)
    if track is None:
        raise OperationError(
            op, "track_not_found", f"no track with id {track_id}", field="track_id"
        )
    return track


def video_track_for(doc: ProjectDocument, op: str, track_id: str | None) -> VideoTrack:
    """The given video track, or the main track when `track_id` is None."""
    if track_id is None:
        return doc.main_track
    track = find_track(doc, op, track_id)
    if not isinstance(track, VideoTrack):
        raise OperationError(
            op,
            "track_kind_mismatch",
            f"track {track.name!r} is an {track.kind} track; clips go on video tracks",
            field="track_id",
        )
    return track


def clip_track_for(
    doc: ProjectDocument, op: str, track_id: str | None, kind: Literal["video", "audio"] | None
) -> ClipTrack:
    """The given video or audio track (of `kind`, if given), or the main track when `track_id`
    is None (plans/07-a2)."""
    if track_id is None:
        return doc.main_track
    track = find_track(doc, op, track_id)
    if isinstance(track, OverlayTrack) or (kind is not None and track.kind != kind):
        expected = f"{kind} tracks" if kind else "video or audio tracks"
        raise OperationError(
            op,
            "track_kind_mismatch",
            f"track {track.name!r} is a {track.kind} track; this clip goes on {expected}",
            field="track_id",
        )
    return track


def clips_of(track: ClipTrack) -> list[AnyClip]:
    """The track's clip list, typed for code that handles video and audio tracks alike. The
    clip's class always matches its track's kind (operations only move clips between tracks of
    the same kind)."""
    return cast(list[AnyClip], track.clips)


def overlay_track_for(doc: ProjectDocument, op: str, track_id: str | None) -> OverlayTrack:
    """The given overlay track, or the default (topmost) one when `track_id` is None."""
    if track_id is None:
        track = doc.default_overlay_track
        if track is None:
            raise OperationError(
                op,
                "no_overlay_track",
                "the project has no overlay track; call add_track(kind='overlay') first",
                field="track_id",
            )
        return track
    found = find_track(doc, op, track_id)
    if not isinstance(found, OverlayTrack):
        raise OperationError(
            op,
            "track_kind_mismatch",
            f"track {found.name!r} is a {found.kind} track; text goes on overlay tracks",
            field="track_id",
        )
    return found


def check_unlocked(op: str, track: AnyTrack) -> None:
    if track.locked:
        raise OperationError(
            op,
            "track_locked",
            f"track {track.name!r} ({track.id}) is locked; unlock it with update_track first",
            field="track_id",
        )


def check_overlap(op: str, track: ClipTrack, clip: AnyClip, field: str) -> None:
    """Reject if `clip` overlaps any other clip on `track`."""
    for other in track.clips:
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


def moving_tracks(doc: ProjectDocument, edited: Collection[TrackId]) -> list[AnyTrack]:
    """Tracks a ripple moves: the edited ones, plus every unlocked sync-locked track.
    Locked tracks never move."""
    return [t for t in doc.tracks if not t.locked and (t.id in edited or t.sync_lock)]


def ripple(
    doc: ProjectDocument,
    op: str,
    edited: Collection[TrackId],
    at_ms: int,
    delta_ms: int,
    *,
    excluded_track: TrackId | None = None,
) -> None:
    """Sync-lock ripple (07-a1 §4.5): on every moving track, shift everything starting at or
    after `at_ms` by `delta_ms`. Items starting before `at_ms` never move.

    A negative ripple closes `[at_ms + delta_ms, at_ms)`. If a clip on another moving video or
    audio track intersects that range, items would slide into it, so the edit is rejected with
    `ripple_blocked` before anything moves. Overlay items may overlap and never block."""
    if delta_ms == 0:
        return
    tracks = [track for track in moving_tracks(doc, edited) if track.id != excluded_track]
    if delta_ms < 0:
        closed_start = at_ms + delta_ms
        for track in tracks:
            if track.id in edited or isinstance(track, OverlayTrack):
                continue
            for clip in track.clips:
                if clip.timeline_start_ms < at_ms and clip.timeline_end_ms > closed_start:
                    raise OperationError(
                        op,
                        "ripple_blocked",
                        f"closing the gap {closed_start}-{at_ms} ms would move clips on "
                        f"sync-locked track {track.name!r} ({track.id}) into clip {clip.id} "
                        f"({clip.timeline_start_ms}-{clip.timeline_end_ms} ms). Use "
                        "remove_ranges to cut this time from every sync-locked track, or "
                        "turn off sync_lock on that track with update_track.",
                    )
    for track in tracks:
        movable: list[AnyClip] | list[TextItem] = (
            track.items if isinstance(track, OverlayTrack) else clips_of(track)
        )
        for entry in movable:
            if entry.timeline_start_ms >= at_ms:
                entry.timeline_start_ms = Ms(entry.timeline_start_ms + delta_ms)
