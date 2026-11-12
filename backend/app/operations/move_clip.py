"""The `move_clip` operation (plan 01 §3.3, `make_room` plan 04). Docstrings are the agent's
tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument
from app.domain.types import ClipId, Ms
from app.operations.common import check_not_negative, check_overlap, find_clip
from app.operations.placement import make_room
from app.operations.registry import EditContext, OperationResult, operation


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


@operation("move_clip", MoveClipParams)
def move_clip(doc: ProjectDocument, p: MoveClipParams, ctx: EditContext) -> OperationResult:
    op = "move_clip"
    clip = find_clip(doc, op, p.clip_id)
    if p.make_room:
        clip.timeline_start_ms = make_room(
            doc, op, p.timeline_start_ms, clip.duration_ms, moving=clip
        )
        doc.video_track.clips.append(clip)
        return OperationResult(doc)
    check_not_negative(op, p.timeline_start_ms, "timeline_start_ms")
    clip.timeline_start_ms = p.timeline_start_ms
    check_overlap(doc, op, clip, "timeline_start_ms")
    return OperationResult(doc)
