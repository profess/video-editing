"""Saving edits, undo, and redo: the one write path for project documents (plan §4.2, §4.3).

Both the HTTP edit endpoint and the agent go through `apply_group`. Applying a stored agent
proposal (plan 09 §4.2) uses `apply_group_in`: the same validation, conditional write, and
history insertion inside a transaction the caller owns (it commits or rolls back).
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


class ReplayIdsMismatch(Exception):
    """A replayed operation asked for more ids than were recorded, or left some unused."""

    def __init__(self, op_index: int, message: str):
        super().__init__(f"operation {op_index}: {message}")
        self.op_index = op_index


class _RecordedIds:
    """`new_id` for replay: hands out one operation's recorded ids, in order."""

    def __init__(self, op_index: int, ids: Sequence[str]):
        self.op_index = op_index
        self._ids = iter(ids)
        self._left = len(ids)

    def __call__(self) -> str:
        try:
            value = next(self._ids)
        except StopIteration:
            raise ReplayIdsMismatch(self.op_index, "asked for more ids than recorded") from None
        self._left -= 1
        return value

    def check_consumed(self) -> None:
        if self._left:
            raise ReplayIdsMismatch(self.op_index, f"{self._left} recorded id(s) left unused")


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
        doc, one = _apply_one(doc, index, request, ctx)
        applied.append(one)
    return doc, applied


def _apply_one(
    doc: ProjectDocument, index: int, request: OperationRequest, ctx: EditContext
) -> tuple[ProjectDocument, AppliedOperation]:
    try:
        spec = get_spec(request.op)
        params = parse_params(spec, request.params)
        result = apply_operation(doc, request.op, params, ctx)
    except OperationError as err:
        raise OperationInvalid(index, err.op, err.rule, err.field, err.message) from err
    return result.document, AppliedOperation(
        request.op, params.model_dump(mode="json"), result.created_ids
    )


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
    await _write_group(session, row, base_version, before, after, applied, actor, agent_job_id)
    await session.commit()
    return EditOutcome(after, base_version + 1, applied)


async def apply_group_in(
    session: AsyncSession,
    locked_row: ProjectRow,
    operations: Sequence[OperationRequest],
    ids_per_op: Sequence[Sequence[str]],
    *,
    actor: Actor,
    agent_job_id: str | None,
) -> EditOutcome:
    """Replay `operations` on `locked_row`'s document and write them as one undo group, inside
    the caller's transaction (plan 09 §4.2). The caller has read the project row `FOR UPDATE`
    and owns commit and rollback: nothing here commits or rolls back.

    Each operation gets exactly its own recorded ids (`ids_per_op[i]`); asking for more or
    leaving some unused raises `ReplayIdsMismatch`. Invalid operations raise `OperationInvalid`.
    """
    if not operations:
        raise Unprocessable("operations must not be empty", code="operations_empty")
    if len(ids_per_op) != len(operations):
        raise ReplayIdsMismatch(len(ids_per_op), "one id list per operation is required")
    assets = await load_asset_infos(session, locked_row.id)
    before = document_of(locked_row)
    doc = before
    applied: list[AppliedOperation] = []
    for index, (request, ids) in enumerate(zip(operations, ids_per_op, strict=True)):
        recorded = _RecordedIds(index, ids)
        doc, one = _apply_one(doc, index, request, EditContext(assets=assets, new_id=recorded))
        recorded.check_consumed()
        applied.append(one)
    base_version = locked_row.version
    await _write_group(
        session,
        locked_row,
        base_version,
        before,
        doc,
        applied,
        actor,
        agent_job_id,
        rollback_on_conflict=False,
    )
    return EditOutcome(doc, base_version + 1, applied)


async def _write_group(
    session: AsyncSession,
    row: ProjectRow,
    base_version: int,
    before: ProjectDocument,
    after: ProjectDocument,
    applied: list[AppliedOperation],
    actor: Actor,
    agent_job_id: str | None,
    rollback_on_conflict: bool = True,
) -> None:
    """Conditional document write, redo-branch truncation, and one history row (no commit)."""
    project_id = row.id
    head = row.history_head
    await _save(session, row, base_version, after, head + 1, rollback_on_conflict)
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
    session: AsyncSession,
    row: ProjectRow,
    base_version: int,
    doc: ProjectDocument,
    head: int,
    rollback_on_conflict: bool = True,
) -> None:
    """Conditional write: only succeeds if nobody saved since `base_version`.

    With `rollback_on_conflict=False` (caller-owned transaction, `apply_group_in`) a conflict
    raises without rolling back: a rollback here would release the caller's row locks. The
    caller holds the project row lock, so this is a safety net; the reported version is the
    locked row's."""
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
        if not rollback_on_conflict:
            raise VersionConflict(row.version)
        await session.rollback()
        current = await get_project(session, project_id)
        raise VersionConflict(current.version)
