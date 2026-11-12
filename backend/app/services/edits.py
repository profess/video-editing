"""Saving edits, undo, and redo: the one write path for project documents (plan §4.2, §4.3).

Both the HTTP edit endpoint and the agent go through `apply_group`.
"""

from collections.abc import Callable, Sequence
from dataclasses import dataclass, field
from typing import Any, Literal

from sqlalchemy import delete, select, update
from sqlalchemy.ext.asyncio import AsyncSession

from app.db.models import HistoryRow, ProjectRow, utcnow
from app.domain.document import ProjectDocument
from app.domain.types import new_uuid
from app.errors import Conflict, OperationInvalid, Unprocessable, VersionConflict
from app.operations import EditContext, OperationError, apply_operation
from app.operations.registry import get_spec, parse_params
from app.services.projects import document_of, get_project, load_asset_infos

Actor = Literal["user", "agent"]


@dataclass
class OperationRequest:
    op: str
    params: dict[str, Any] = field(default_factory=dict)


@dataclass
class AppliedOperation:
    op: str
    params: dict[str, Any]
    created_ids: list[str]

    def to_dict(self) -> dict[str, Any]:
        return {"op": self.op, "params": self.params, "created_ids": self.created_ids}


@dataclass
class EditOutcome:
    document: ProjectDocument
    version: int
    applied: list[AppliedOperation]


def apply_in_memory(
    doc: ProjectDocument, operations: Sequence[OperationRequest], ctx: EditContext
) -> tuple[ProjectDocument, list[AppliedOperation]]:
    """Apply a group to a document without touching the database. All or nothing."""
    applied: list[AppliedOperation] = []
    for index, request in enumerate(operations):
        try:
            spec = get_spec(request.op)
            params = parse_params(spec, request.params)
            result = apply_operation(doc, request.op, params, ctx)
        except OperationError as err:
            raise OperationInvalid(index, err.op, err.rule, err.field, err.message) from err
        doc = result.document
        applied.append(
            AppliedOperation(request.op, params.model_dump(mode="json"), result.created_ids)
        )
    return doc, applied


async def apply_group(
    session: AsyncSession,
    project_id: str,
    base_version: int,
    operations: Sequence[OperationRequest],
    actor: Actor = "user",
    agent_job_id: str | None = None,
    new_id: Callable[[], str] = new_uuid,
) -> EditOutcome:
    """Apply `operations` atomically as one undo group, conditional on `base_version`."""
    if not operations:
        raise Unprocessable("operations must not be empty", code="operations_empty")
    row = await get_project(session, project_id)
    if row.version != base_version:
        raise VersionConflict(row.version)
    ctx = EditContext(assets=await load_asset_infos(session, project_id), new_id=new_id)
    before = document_of(row)
    after, applied = apply_in_memory(before, operations, ctx)

    head = row.history_head
    await _save(session, row, base_version, after, head + 1)
    await session.execute(
        delete(HistoryRow).where(HistoryRow.project_id == project_id, HistoryRow.seq > head)
    )
    session.add(
        HistoryRow(
            project_id=project_id,
            seq=head + 1,
            actor=actor,
            agent_job_id=agent_job_id,
            operations=[a.to_dict() for a in applied],
            document_before=before.model_dump(mode="json"),
            document_after=after.model_dump(mode="json"),
        )
    )
    await session.commit()
    return EditOutcome(after, base_version + 1, applied)


async def undo(
    session: AsyncSession, project_id: str, base_version: int
) -> tuple[ProjectDocument, int]:
    row = await get_project(session, project_id)
    if row.version != base_version:
        raise VersionConflict(row.version)
    if row.history_head == 0:
        raise Conflict("nothing to undo", code="nothing_to_undo")
    entry = await _history_entry(session, project_id, row.history_head)
    doc = ProjectDocument.model_validate(entry.document_before)
    await _save(session, row, base_version, doc, row.history_head - 1)
    await session.commit()
    return doc, base_version + 1


async def redo(
    session: AsyncSession, project_id: str, base_version: int
) -> tuple[ProjectDocument, int]:
    row = await get_project(session, project_id)
    if row.version != base_version:
        raise VersionConflict(row.version)
    entry = await _history_entry(session, project_id, row.history_head + 1, missing_ok=True)
    if entry is None:
        raise Conflict("nothing to redo", code="nothing_to_redo")
    doc = ProjectDocument.model_validate(entry.document_after)
    await _save(session, row, base_version, doc, row.history_head + 1)
    await session.commit()
    return doc, base_version + 1


async def list_history(session: AsyncSession, project_id: str) -> tuple[list[HistoryRow], int]:
    row = await get_project(session, project_id)
    result = await session.execute(
        select(HistoryRow).where(HistoryRow.project_id == project_id).order_by(HistoryRow.seq)
    )
    return list(result.scalars()), row.history_head


async def _history_entry(
    session: AsyncSession, project_id: str, seq: int, missing_ok: bool = False
) -> Any:
    result = await session.execute(
        select(HistoryRow).where(HistoryRow.project_id == project_id, HistoryRow.seq == seq)
    )
    entry = result.scalar_one_or_none()
    if entry is None and not missing_ok:
        raise Conflict(f"history entry {seq} is missing", code="history_missing")
    return entry


async def _save(
    session: AsyncSession, row: ProjectRow, base_version: int, doc: ProjectDocument, head: int
) -> None:
    """Conditional write: only succeeds if nobody saved since `base_version`."""
    project_id = row.id  # read before a rollback expires the row
    result = await session.execute(
        update(ProjectRow)
        .where(ProjectRow.id == project_id, ProjectRow.version == base_version)
        .values(
            document=doc.model_dump(mode="json"),
            version=base_version + 1,
            history_head=head,
            updated_at=utcnow(),
        )
        .execution_options(synchronize_session=False)
    )
    if result.rowcount != 1:  # type: ignore[attr-defined]
        await session.rollback()
        current = await get_project(session, project_id)
        raise VersionConflict(current.version)
