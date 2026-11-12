"""The `move_clip` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument
from app.domain.types import ClipId, Ms
from app.operations.common import (
    check_not_negative,
    check_overlap,
    find_clip,
    ripple,
)
from app.operations.registry import EditContext, OperationError, OperationResult, operation


class MoveClipParams(BaseModel):
    """Move a clip to a new start time. With insert=false the clip must not overlap any
    other clip. With insert=true the clip is lifted out (later items move left to close
    its slot), then inserted at timeline_start_ms (measured after lifting), and every clip
    and text item starting at or after that point moves right by the clip's duration.
    Use insert=true to reorder clips, e.g. timeline_start_ms=0 to move a clip to the beginning."""

    clip_id: ClipId = Field(description="Id of the clip to move.")
    timeline_start_ms: Ms = Field(description="New start time on the timeline (ms).")
    insert: bool = Field(
        default=False, description="Insert-move (reorder) instead of a plain move."
    )


@operation("move_clip", MoveClipParams)
def move_clip(doc: ProjectDocument, p: MoveClipParams, ctx: EditContext) -> OperationResult:
    op = "move_clip"
    clip = find_clip(doc, op, p.clip_id)
    check_not_negative(op, p.timeline_start_ms, "timeline_start_ms")
    if not p.insert:
        clip.timeline_start_ms = p.timeline_start_ms
        check_overlap(doc, op, clip, "timeline_start_ms")
        return OperationResult(doc)

    doc.video_track.clips.remove(clip)
    ripple(doc, clip.timeline_end_ms, -clip.duration_ms)
    target = p.timeline_start_ms
    for other in doc.video_track.clips:
        if other.timeline_start_ms < target < other.timeline_end_ms:
            raise OperationError(
                op,
                "inside_clip",
                f"insert point {target} ms falls inside clip {other.id} "
                f"({other.timeline_start_ms}-{other.timeline_end_ms} ms); "
                "use a clip boundary or a gap",
                field="timeline_start_ms",
            )
    ripple(doc, target, clip.duration_ms)
    clip.timeline_start_ms = target
    doc.video_track.clips.append(clip)
    return OperationResult(doc)
