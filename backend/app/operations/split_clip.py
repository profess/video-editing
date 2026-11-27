"""The `split_clip` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument, VideoClip
from app.domain.types import ClipId, Ms
from app.operations.common import (
    check_min_duration,
    check_unlocked,
    find_clip,
)
from app.operations.registry import EditContext, OperationError, OperationResult, operation


class SplitClipParams(BaseModel):
    """Split a clip into two adjacent clips at a timeline time. The left half keeps the
    original id; the right half gets a new id, which is returned."""

    clip_id: ClipId = Field(description="Id of the clip to split.")
    at_ms: Ms = Field(description="Timeline time (ms) to split at; must be inside the clip.")


@operation("split_clip", SplitClipParams)
def split_clip(doc: ProjectDocument, p: SplitClipParams, ctx: EditContext) -> OperationResult:
    op = "split_clip"
    track, clip = find_clip(doc, op, p.clip_id)
    check_unlocked(op, track)
    if not clip.timeline_start_ms < p.at_ms < clip.timeline_end_ms:
        raise OperationError(
            op,
            "outside_clip",
            f"at_ms must be strictly inside the clip "
            f"({clip.timeline_start_ms}-{clip.timeline_end_ms} ms)",
            field="at_ms",
        )
    offset = p.at_ms - clip.timeline_start_ms
    check_min_duration(doc, op, offset, "at_ms")
    check_min_duration(doc, op, clip.timeline_end_ms - p.at_ms, "at_ms")
    right = VideoClip(
        id=ClipId(ctx.new_id()),
        asset_id=clip.asset_id,
        timeline_start_ms=p.at_ms,
        source_in_ms=Ms(clip.source_in_ms + offset),
        source_out_ms=clip.source_out_ms,
    )
    clip.source_out_ms = Ms(clip.source_in_ms + offset)
    track.clips.append(right)
    return OperationResult(doc, [right.id])
