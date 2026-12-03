"""The `delete_clip` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument
from app.domain.types import ClipId
from app.operations.common import check_unlocked, clips_of, find_clip, ripple
from app.operations.registry import EditContext, OperationResult, operation


class DeleteClipParams(BaseModel):
    """Remove a clip from its track. With ripple=true, everything that starts at or after the
    deleted clip's end, on its track and on every sync-locked track, moves left by its
    duration, closing the gap."""

    clip_id: ClipId = Field(description="Id of the clip to delete.")
    ripple: bool = Field(default=False, description="Close the gap left by the deleted clip.")


@operation("delete_clip", DeleteClipParams)
def delete_clip(doc: ProjectDocument, p: DeleteClipParams, ctx: EditContext) -> OperationResult:
    op = "delete_clip"
    track, clip = find_clip(doc, op, p.clip_id)
    check_unlocked(op, track)
    clips_of(track).remove(clip)
    if p.ripple:
        ripple(doc, op, {track.id}, clip.timeline_end_ms, -clip.duration_ms)
    return OperationResult(doc)
