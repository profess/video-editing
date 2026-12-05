"""The make-room rule for placing a clip without overlap (plan 04 §2.1, §4.2). Pure.

Used by `add_clip` and `move_clip` with `make_room=true`. The frontend mirrors it in
`features/timeline/geometry.ts` (`makeRoom`) for the live drag preview; both implement the
canonical cases R1-R16 of plan 04 §4.1.
"""

from app.domain.document import AnyClip, ClipTrack, ProjectDocument
from app.domain.types import Ms, TrackId
from app.operations.common import check_not_negative, clips_of, ripple


def make_room(
    doc: ProjectDocument,
    op: str,
    track: ClipTrack,
    drop_ms: Ms,
    duration_ms: Ms,
    moving: AnyClip | None = None,
    excluded_track: TrackId | None = None,
) -> Ms:
    """Apply the rule to `doc` in place and return where the placed clip starts.

    `drop_ms` is measured on the timeline as it is now (before anything moves). `moving` is
    the clip being moved within `track`, still at its old position, or None for a new clip
    or one arriving from another track;
    it is removed from the track here and the caller sets its start and appends it again.

    - Dropped inside another clip (start <= drop < end): insert at that clip's nearest edge
      (ties go to the start); a moved clip's old slot closes first; everything from the
      insert point moves right by `duration_ms`.
    - Dropped in empty space: land exactly at `drop_ms`; if the next clip starts too early,
      it and everything after it move right by the shortfall. A moved clip's slot stays.
    Other tracks follow through the sync-lock `ripple()` (which may raise `ripple_blocked`).
    """
    check_not_negative(op, drop_ms, "timeline_start_ms")
    others = [c for c in track.clips if c is not moving]
    target = next((c for c in others if c.timeline_start_ms <= drop_ms < c.timeline_end_ms), None)
    if moving is not None:
        clips_of(track).remove(moving)

    if target is not None:
        start, end = target.timeline_start_ms, target.timeline_end_ms
        at = start if drop_ms - start <= end - drop_ms else end
        if moving is not None:
            old_end, length = moving.timeline_end_ms, moving.duration_ms
            ripple(doc, op, {track.id}, old_end, -length)  # close the moved clip's old slot
            if at >= old_end:
                at = Ms(at - length)
        ripple(doc, op, {track.id}, at, duration_ms, excluded_track=excluded_track)
        return Ms(at)

    following = [c for c in others if c.timeline_start_ms >= drop_ms]
    if following:
        nearest = min(c.timeline_start_ms for c in following)
        shortfall = drop_ms + duration_ms - nearest
        if shortfall > 0:
            ripple(doc, op, {track.id}, nearest, shortfall, excluded_track=excluded_track)
    return drop_ms
