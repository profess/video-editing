"""The `delete_clip` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument
from app.domain.types import ClipId
from app.operations.common import (
    find_clip,
    ripple,
)
from app.operations.registry import EditContext, OperationResult, operation


class DeleteClipParams(BaseModel):
    """Remove a clip from the video track. With ripple=true, every clip and text item that
    starts at or after the deleted clip's end moves left by its duration, closing the gap."""

    clip_id: ClipId = Field(description="Id of the clip to delete.")
    ripple: bool = Field(default=False, description="Close the gap left by the deleted clip.")


@operation("delete_clip", DeleteClipParams)
def delete_clip(doc: ProjectDocument, p: DeleteClipParams, ctx: EditContext) -> OperationResult:
    clip = find_clip(doc, "delete_clip", p.clip_id)
    doc.video_track.clips.remove(clip)
    if p.ripple:
        ripple(doc, clip.timeline_end_ms, -clip.duration_ms)
    return OperationResult(doc)
