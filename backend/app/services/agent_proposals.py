"""Agent proposals (plan 09 §4.2, §4.4): apply a stored Plan-mode proposal exactly as reviewed,
and resolve the chain of a Revise request.

A proposal lives in its agent job's `result` (P9-c). Apply replays the recorded operations with
their recorded ids through `services/edits.apply_group_in`, in one transaction that locks the
job row and then the project row, so the saved document equals the reviewed `document_after`.
"""

from typing import Any

from pydantic import ValidationError
from sqlalchemy import select
from sqlalchemy.ext.asyncio import AsyncSession

from app.agent.results import SUPPORTED_PROPOSAL_FORMATS, ProposalAgentResult
from app.db.models import JobRow, ProjectRow
from app.domain.document import ProjectDocument
from app.errors import Conflict, NotFound, OperationInvalid, Unprocessable, VersionConflict
from app.services.edits import OperationRequest, ReplayIdsMismatch, apply_group_in

MAX_FEEDBACK_HISTORY = 5


class ProposalReplayFailed(Conflict):
    code = "proposal_replay_failed"


class ProposalUnsupported(Conflict):
    code = "proposal_unsupported"


def _job_not_found(job_id: str) -> NotFound:
    return NotFound(f"no applicable proposal in job {job_id}", code="job_not_found")


def _canonical(document: Any) -> dict[str, Any]:
    dumped: dict[str, Any] = ProjectDocument.model_validate(document).model_dump(mode="json")
    return dumped


async def apply_proposal(session: AsyncSession, job_id: str) -> int:
    """Save the proposal of `job_id` as one agent undo group; return the applied version.

    Check order (plan 09 §4.2): 1 not an applicable proposal → 404 `job_not_found`;
    2 already applied → the recorded version (no write); 3 unknown format → 409
    `proposal_unsupported`; 4 project changed → 409 `version_conflict`; 5 replay fails or differs
    from `document_after` → 409 `proposal_replay_failed` (rolled back); 6 write and commit.
    """
    try:
        return await _apply(session, job_id)
    except Exception:
        await session.rollback()
        raise


async def _apply(session: AsyncSession, job_id: str) -> int:
    job = (
        await session.execute(
            select(JobRow)
            .where(JobRow.id == job_id)
            .with_for_update()
            .execution_options(populate_existing=True)
        )
    ).scalar_one_or_none()
    raw = job.result if job is not None else None
    proposal = raw.get("proposal") if isinstance(raw, dict) else None
    # 1. Only a succeeded agent job with a non-null proposal can be applied.
    if (
        job is None
        or raw is None
        or job.kind != "agent"
        or job.status != "succeeded"
        or raw.get("kind") != "proposal"
        or not isinstance(proposal, dict)
    ):
        raise _job_not_found(job_id)
    # 2. Idempotent: a retry after success returns the original version.
    applied_version = raw.get("applied_version")
    if applied_version is not None:
        await session.rollback()  # release the job-row lock; nothing to write
        return int(applied_version)
    # 3. A format this server can't replay.
    if proposal.get("format") not in SUPPORTED_PROPOSAL_FORMATS:
        raise ProposalUnsupported("this proposal was made by an older version of the app")
    base_version = proposal.get("base_version")
    if not isinstance(base_version, int) or isinstance(base_version, bool):
        raise ProposalReplayFailed("the proposal has no valid base version")
    # 4. The project must still be at the proposal's base (read under a row lock, so no edit can
    # commit between here and the write, and the version is not a stale snapshot read).
    project = (
        await session.execute(
            select(ProjectRow)
            .where(ProjectRow.id == job.project_id)
            .with_for_update()
            .execution_options(populate_existing=True)
        )
    ).scalar_one_or_none()
    if project is None:
        raise _job_not_found(job_id)
    if project.version != base_version:
        raise VersionConflict(project.version)
    # 5. Replay with each operation's own recorded ids; the result must equal what was reviewed.
    try:
        parsed = ProposalAgentResult.model_validate(raw).proposal
    except ValidationError as err:
        raise ProposalReplayFailed("the stored proposal is not valid") from err
    if parsed is None:  # unreachable: check 1 saw a dict
        raise _job_not_found(job_id)
    try:
        outcome = await apply_group_in(
            session,
            project,
            [OperationRequest(o.op, o.params) for o in parsed.operations],
            [o.created_ids for o in parsed.operations],
            actor="agent",
            agent_job_id=job_id,
        )
    except (OperationInvalid, ReplayIdsMismatch, Unprocessable) as err:
        raise ProposalReplayFailed(f"replaying the proposal failed: {err}") from err
    if outcome.document.model_dump(mode="json") != _canonical(parsed.document_after):
        raise ProposalReplayFailed("replaying the proposal gave a different result")
    # 6. Record the applied version (a new dict: SQLAlchemy does not see in-place JSON changes).
    job.result = {**raw, "applied_version": outcome.version}
    await session.commit()
    return outcome.version


async def resolve_revision(
    session: AsyncSession, project_id: str, previous_job_id: str, feedback: str
) -> dict[str, Any]:
    """The stored input of a Revise job (plan 09 §4.4): `root_prompt`, `feedback_history` (the
    previous chain's feedback plus this one, last 5), and `previous_job_id`. The previous job
    must be a succeeded, unapplied, non-null, supported-format proposal in the same project;
    anything else is 422 `revise_not_allowed`."""
    job = await session.get(JobRow, previous_job_id, populate_existing=True)
    raw = job.result if job is not None else None
    proposal = raw.get("proposal") if isinstance(raw, dict) else None
    if (
        job is None
        or raw is None
        or job.project_id != project_id
        or job.kind != "agent"
        or job.status != "succeeded"
        or raw.get("kind") != "proposal"
        or not isinstance(proposal, dict)
        or proposal.get("format") not in SUPPORTED_PROPOSAL_FORMATS
        or raw.get("applied_version") is not None
    ):
        raise Unprocessable(
            "only an unapplied proposal can be revised; send a new request instead",
            code="revise_not_allowed",
        )
    previous_input = job.input or {}
    root_prompt = previous_input.get("root_prompt") or previous_input.get("prompt", "")
    history = [*previous_input.get("feedback_history", []), feedback][-MAX_FEEDBACK_HISTORY:]
    return {
        "root_prompt": root_prompt,
        "feedback_history": history,
        "previous_job_id": previous_job_id,
    }
