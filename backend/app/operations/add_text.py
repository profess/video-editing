"""The `add_text` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument, TextItem, TextStyle
from app.domain.types import Ms, TextId, TrackId
from app.operations.common import (
    check_min_duration,
    check_not_negative,
    check_unlocked,
    overlay_track_for,
)
from app.operations.registry import EditContext, OperationResult, operation
from app.operations.text_common import TextStylePatch, check_text


class AddTextParams(BaseModel):
    """Add a text overlay (title or caption) shown from timeline_start_ms for duration_ms.
    Text may overlap other text and may extend past the end of the video. Returns its id."""

    text: str = Field(description="The text to show (at most 200 characters, 3 lines).")
    timeline_start_ms: Ms = Field(description="When the text appears (ms).")
    duration_ms: Ms = Field(description="How long the text is shown (ms).")
    style: TextStylePatch = Field(default_factory=TextStylePatch, description="Optional styling.")
    track_id: TrackId | None = Field(
        default=None, description="Overlay track to add it to. Omit for the topmost one."
    )


@operation("add_text", AddTextParams)
def add_text(doc: ProjectDocument, p: AddTextParams, ctx: EditContext) -> OperationResult:
    op = "add_text"
    track = overlay_track_for(doc, op, p.track_id)
    check_unlocked(op, track)
    check_text(op, p.text)
    check_not_negative(op, p.timeline_start_ms, "timeline_start_ms")
    check_min_duration(doc, op, p.duration_ms, "duration_ms")
    item = TextItem(
        id=TextId(ctx.new_id()),
        text=p.text,
        timeline_start_ms=p.timeline_start_ms,
        duration_ms=p.duration_ms,
        style=p.style.merge_into(TextStyle()),
    )
    track.items.append(item)
    return OperationResult(doc, [item.id])
