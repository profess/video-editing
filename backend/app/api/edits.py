"""Edit operations, undo/redo, and history routes (plan §5.3, §5.4)."""

from fastapi import APIRouter, Depends
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.schemas import (
    DocumentResponse,
    HistoryEntryOut,
    OperationResultOut,
    OperationsRequest,
    OperationsResponse,
    VersionedRequest,
)
from app.deps import get_session
from app.services import edits

router = APIRouter()


@router.post("/projects/{project_id}/operations")
async def apply_operations(
    project_id: str, body: OperationsRequest, session: AsyncSession = Depends(get_session)
) -> OperationsResponse:
    requests = [
        edits.OperationRequest(item.op, item.params.model_dump(mode="json", exclude_unset=True))
        for item in body.operations
    ]
    outcome = await edits.apply_group(
        session, project_id, body.base_version, requests, actor="user"
    )
    return OperationsResponse(
        version=outcome.version,
        document=outcome.document,
        results=[OperationResultOut(op=a.op, created_ids=a.created_ids) for a in outcome.applied],
    )


@router.post("/projects/{project_id}/undo")
async def undo(
    project_id: str, body: VersionedRequest, session: AsyncSession = Depends(get_session)
) -> DocumentResponse:
    document, version = await edits.undo(session, project_id, body.base_version)
    return DocumentResponse(version=version, document=document)


@router.post("/projects/{project_id}/redo")
async def redo(
    project_id: str, body: VersionedRequest, session: AsyncSession = Depends(get_session)
) -> DocumentResponse:
    document, version = await edits.redo(session, project_id, body.base_version)
    return DocumentResponse(version=version, document=document)


@router.get("/projects/{project_id}/history")
async def history(
    project_id: str, session: AsyncSession = Depends(get_session)
) -> list[HistoryEntryOut]:
    rows, head = await edits.list_history(session, project_id)
    return [HistoryEntryOut.of(row, head) for row in rows]
