"""The `move_clip` operation (plan 01 §3.3, `make_room` plan 04, tracks 07-a1). Docstrings are
the agent's tool description."""

from typing import Self

from pydantic import BaseModel, Field, model_validator

from app.domain.document import ProjectDocument
from app.domain.types import ClipId, Ms, TrackId
from app.operations.common import (
    check_not_negative,
    check_overlap,
    check_unlocked,
    clip_track_for,
    clips_of,
    find_clip,
)
from app.operations.placement import make_room
from app.operations.registry import EditContext, OperationError, OperationResult, operation
from app.operations.tracks import AddTrackParams, NewClipTrackParams, add_track


class MoveClipParams(BaseModel):
    """Move a clip to a new start time, measured on the timeline as it is now. With
    make_room=false the clip must not overlap any other clip. With make_room=true it never
    fails on overlap: placed inside another clip it is inserted at that clip's nearest edge
    (a reorder: its old slot closes, and everything after the insert point moves right);
    placed in empty space it lands exactly there and later clips move right just enough.
    Use make_room=true to reorder clips, e.g. timeline_start_ms=0 to move a clip to the
    beginning."""

    clip_id: ClipId = Field(description="Id of the clip to move.")
    timeline_start_ms: Ms = Field(description="New start time on the timeline (ms).")
    make_room: bool = Field(
        default=False, description="Move other clips to make room instead of failing."
    )
    track_id: TrackId | None = Field(
        default=None,
        description=(
            "Track to move it to (same kind: video to video, audio to audio). Omit to keep it "
            "on its current track. Moving to another track leaves a gap where it was."
        ),
    )

    new_track: NewClipTrackParams | None = None

    @model_validator(mode="after")
    def _exclusive_destination(self) -> Self:
        if self.track_id is not None and self.new_track is not None:
            raise ValueError("give track_id or new_track, not both")
        return self


@operation("move_clip", MoveClipParams)
def move_clip(doc: ProjectDocument, p: MoveClipParams, ctx: EditContext) -> OperationResult:
    op = "move_clip"
    source, clip = find_clip(doc, op, p.clip_id)
    check_unlocked(op, source)
    track_id = p.track_id
    created: list[str] = []
    if p.new_track is not None:
        if p.new_track.kind != source.kind:
            raise OperationError(
                op, "track_kind_mismatch", "new track must match the clip kind", "new_track"
            )
        created = add_track(
            doc, AddTrackParams(kind=p.new_track.kind, name=p.new_track.name), ctx
        ).created_ids
        track_id = TrackId(created[0])
    target = source if track_id is None else clip_track_for(doc, op, track_id, source.kind)
    check_unlocked(op, target)
    if target is not source:
        clips_of(source).remove(clip)
        clips_of(target).append(clip)
    if p.make_room:
        moving = clip if target is source else None
        if moving is None:
            clips_of(target).remove(clip)
        clip.timeline_start_ms = make_room(
            doc,
            op,
            target,
            p.timeline_start_ms,
            clip.duration_ms,
            moving=moving,
            excluded_track=source.id if source is not target else None,
        )
        clips_of(target).append(clip)
        return OperationResult(doc, created)
    check_not_negative(op, p.timeline_start_ms, "timeline_start_ms")
    clip.timeline_start_ms = p.timeline_start_ms
    check_overlap(op, target, clip, "timeline_start_ms")
    return OperationResult(doc, created)
