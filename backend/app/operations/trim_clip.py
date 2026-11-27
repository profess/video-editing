"""The `trim_clip` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument
from app.domain.types import ClipId, Ms
from app.operations.common import (
    check_min_duration,
    check_overlap,
    check_unlocked,
    find_clip,
    ripple,
)
from app.operations.registry import EditContext, OperationError, OperationResult, operation


class TrimClipParams(BaseModel):
    """Change which part of the source a clip uses. The clip keeps its timeline start;
    its duration changes. With ripple=true, everything starting at or after the clip's old
    end, on its track and on every sync-locked track, shifts by the change in duration
    (left when shorter). Example:
    trimming the first 5 s off a clip = source_in_ms + 5000 with ripple=true."""

    clip_id: ClipId = Field(description="Id of the clip to trim.")
    source_in_ms: Ms | None = Field(
        default=None, description="New source in point (ms). Omit to keep."
    )
    source_out_ms: Ms | None = Field(
        default=None, description="New source out point (ms). Omit to keep."
    )
    ripple: bool = Field(default=False, description="Shift later items by the change in duration.")


@operation("trim_clip", TrimClipParams)
def trim_clip(doc: ProjectDocument, p: TrimClipParams, ctx: EditContext) -> OperationResult:
    op = "trim_clip"
    track, clip = find_clip(doc, op, p.clip_id)
    check_unlocked(op, track)
    new_in = clip.source_in_ms if p.source_in_ms is None else p.source_in_ms
    new_out = clip.source_out_ms if p.source_out_ms is None else p.source_out_ms
    if new_in == clip.source_in_ms and new_out == clip.source_out_ms:
        raise OperationError(op, "nothing_to_change", "give a new source_in_ms or source_out_ms")
    asset = ctx.assets.get(clip.asset_id)
    if asset is None:
        raise OperationError(op, "asset_not_found", f"asset {clip.asset_id} is missing")
    if new_in < 0 or new_out > asset.duration_ms or new_in >= new_out:
        raise OperationError(
            op,
            "source_range_invalid",
            f"source range must satisfy 0 <= in < out <= {asset.duration_ms} ms",
            field="source_in_ms" if p.source_in_ms is not None else "source_out_ms",
        )
    check_min_duration(doc, op, new_out - new_in, "source_out_ms")
    old_end = clip.timeline_end_ms
    delta = (new_out - new_in) - clip.duration_ms
    if p.ripple:
        ripple(doc, op, {track.id}, old_end, delta)
    clip.source_in_ms = Ms(new_in)
    clip.source_out_ms = Ms(new_out)
    if not p.ripple:
        check_overlap(op, track, clip, "source_out_ms")
    return OperationResult(doc)
