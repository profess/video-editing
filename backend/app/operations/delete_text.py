"""The `delete_text` operation (plan §3.3). Docstrings are the agent's tool description."""

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument
from app.domain.types import TextId
from app.operations.common import check_unlocked, find_text
from app.operations.registry import EditContext, OperationResult, operation


class DeleteTextParams(BaseModel):
    """Remove a text overlay."""

    text_id: TextId = Field(description="Id of the text item to delete.")


@operation("delete_text", DeleteTextParams)
def delete_text(doc: ProjectDocument, p: DeleteTextParams, ctx: EditContext) -> OperationResult:
    op = "delete_text"
    track, item = find_text(doc, op, p.text_id)
    check_unlocked(op, track)
    track.items.remove(item)
    return OperationResult(doc)
