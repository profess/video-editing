"""The `update_text` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import OverlayTrack, ProjectDocument
from app.domain.types import Ms, TextId, TrackId
from app.operations.common import (
    check_min_duration,
    check_not_negative,
    check_unlocked,
    find_text,
    find_track,
)
from app.operations.registry import EditContext, OperationError, OperationResult, operation
from app.operations.text_common import TextStylePatch, check_text


class UpdateTextParams(BaseModel):
    """Change a text overlay. Only the given fields change; style fields are merged into
    the existing style."""

    text_id: TextId = Field(description="Id of the text item to change.")
    text: str | None = Field(default=None, description="New text.")
    timeline_start_ms: Ms | None = Field(default=None, description="New start time (ms).")
    duration_ms: Ms | None = Field(default=None, description="New duration (ms).")
    track_id: TrackId | None = Field(default=None, description="Destination overlay track.")
    style: TextStylePatch | None = Field(default=None, description="Style fields to change.")


@operation("update_text", UpdateTextParams)
def update_text(doc: ProjectDocument, p: UpdateTextParams, ctx: EditContext) -> OperationResult:
    op = "update_text"
    track, item = find_text(doc, op, p.text_id)
    check_unlocked(op, track)
    style_changes = p.style.model_dump(exclude_none=True) if p.style else {}
    if (
        p.text is None
        and p.timeline_start_ms is None
        and p.duration_ms is None
        and p.track_id is None
        and not style_changes
    ):
        raise OperationError(op, "nothing_to_change", "give at least one field to change")
    if p.track_id is not None and p.track_id != track.id:
        target = find_track(doc, op, p.track_id)
        if not isinstance(target, OverlayTrack):
            raise OperationError(
                op, "track_kind_mismatch", "destination must be an overlay track", "track_id"
            )
        check_unlocked(op, target)
        track.items.remove(item)
        target.items.append(item)
    if p.text is not None:
        check_text(op, p.text)
        item.text = p.text
    if p.timeline_start_ms is not None:
        check_not_negative(op, p.timeline_start_ms, "timeline_start_ms")
        item.timeline_start_ms = p.timeline_start_ms
    if p.duration_ms is not None:
        check_min_duration(doc, op, p.duration_ms, "duration_ms")
        item.duration_ms = p.duration_ms
    if p.style is not None:
        item.style = p.style.merge_into(item.style)
    return OperationResult(doc)
