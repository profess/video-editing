"""The `add_clip` operation (plan 01 §3.3, `make_room` plan 04). Docstrings are the agent's
tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument, VideoClip
from app.domain.types import AssetId, ClipId, Ms
from app.operations.common import (
    check_min_duration,
    check_not_negative,
    check_overlap,
)
from app.operations.placement import make_room
from app.operations.registry import EditContext, OperationError, OperationResult, operation


class AddClipParams(BaseModel):
    """Place a range of an uploaded asset on the video track. Returns the new clip's id.
    With make_room=false it fails if it would overlap an existing clip. With make_room=true
    it never fails on overlap: placed inside a clip, it is inserted at that clip's nearest
    edge and everything after moves right; placed in a gap that is too short, later clips
    move right just enough."""

    asset_id: AssetId = Field(description="Id of the asset to place.")
    timeline_start_ms: Ms | None = Field(
        default=None,
        description=(
            "Where the clip starts on the timeline (ms). Omit to append after the last clip."
        ),
    )
    source_in_ms: Ms = Field(
        default=Ms(0), description="Start of the used range within the asset (ms)."
    )
    source_out_ms: Ms | None = Field(
        default=None,
        description="End of the used range within the asset (ms). Omit for the asset's end.",
    )
    make_room: bool = Field(
        default=False, description="Move other clips to make room instead of failing."
    )


@operation("add_clip", AddClipParams)
def add_clip(doc: ProjectDocument, p: AddClipParams, ctx: EditContext) -> OperationResult:
    op = "add_clip"
    asset = ctx.assets.get(p.asset_id)
    if asset is None:
        raise OperationError(
            op, "asset_not_found", f"no asset with id {p.asset_id}", field="asset_id"
        )
    source_out = asset.duration_ms if p.source_out_ms is None else p.source_out_ms
    if p.source_in_ms < 0 or source_out > asset.duration_ms or p.source_in_ms >= source_out:
        raise OperationError(
            op,
            "source_range_invalid",
            f"source range must satisfy 0 <= in < out <= {asset.duration_ms} ms",
            field="source_in_ms",
        )
    check_min_duration(doc, op, source_out - p.source_in_ms, "source_out_ms")
    if p.timeline_start_ms is None:
        start = max((c.timeline_end_ms for c in doc.video_track.clips), default=Ms(0))
    else:
        start = p.timeline_start_ms
    check_not_negative(op, start, "timeline_start_ms")
    if p.make_room and p.timeline_start_ms is not None:
        start = make_room(doc, op, start, Ms(source_out - p.source_in_ms))
    clip = VideoClip(
        id=ClipId(ctx.new_id()),
        asset_id=p.asset_id,
        timeline_start_ms=start,
        source_in_ms=p.source_in_ms,
        source_out_ms=Ms(source_out),
    )
    if not p.make_room:
        check_overlap(doc, op, clip, "timeline_start_ms")
    doc.video_track.clips.append(clip)
    return OperationResult(doc, [clip.id])
