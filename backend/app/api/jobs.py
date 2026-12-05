"""Agent requests, exports, and job status routes (plan §5.5)."""

from typing import Any

from fastapi import APIRouter, BackgroundTasks, Depends
from fastapi.responses import FileResponse
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.schemas import (
    AgentRequest,
    ApplyProposalOut,
    JobAccepted,
    JobOut,
    VersionedRequest,
)
from app.deps import AppDeps, get_deps, get_session
from app.errors import Conflict, NotFound, Unprocessable, VersionConflict
from app.jobs.runner import create_job, get_job, list_jobs
from app.render.payload import assets_for_export
from app.services.agent_proposals import apply_proposal, resolve_revision
from app.services.media import check_export_media
from app.services.projects import document_of, get_project

router = APIRouter()


@router.post("/projects/{project_id}/agent", status_code=202)
async def start_agent(
    project_id: str,
    body: AgentRequest,
    background: BackgroundTasks,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> JobAccepted:
    row = await get_project(session, project_id)
    if row.version != body.base_version:
        raise VersionConflict(row.version)
    job_input: dict[str, Any] = {
        "base_version": body.base_version,
        "prompt": body.prompt,
        "mode": body.mode,
    }
    if body.revise is not None:
        if body.mode != "propose":
            raise Unprocessable(
                "only a Plan-mode request can revise a proposal", code="revise_not_allowed"
            )
        job_input |= await resolve_revision(
            session, project_id, body.revise.previous_job_id, body.prompt
        )
    job = await create_job(session, project_id, "agent", job_input)
    background.add_task(deps.runner.run, job.id)
    return JobAccepted(job_id=job.id)


@router.post("/jobs/{job_id}/apply")
async def apply_job_proposal(
    job_id: str, session: AsyncSession = Depends(get_session)
) -> ApplyProposalOut:
    """Save a Plan-mode proposal exactly as reviewed (plan 09 §4.2). Idempotent."""
    return ApplyProposalOut(applied_version=await apply_proposal(session, job_id))


@router.post("/projects/{project_id}/exports", status_code=202)
async def start_export(
    project_id: str,
    body: VersionedRequest,
    background: BackgroundTasks,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> JobAccepted:
    row = await get_project(session, project_id)
    if row.version != body.base_version:
        raise VersionConflict(row.version)
    document = document_of(row)
    if document.duration_ms == 0:
        raise Unprocessable("the project is empty; add a clip or text first", code="project_empty")
    if document.duration_ms > deps.settings.render_max_duration_ms:
        raise Conflict(
            "the project exceeds the export duration limit",
            code="too_long",
            details={"max_duration_ms": deps.settings.render_max_duration_ms},
        )
    await check_export_media(session, sorted(assets_for_export(document)))
    job = await create_job(
        session,
        project_id,
        "export",
        {"version": row.version, "document": document.model_dump(mode="json")},
    )
    background.add_task(deps.runner.run, job.id)
    return JobAccepted(job_id=job.id)


@router.get("/jobs/{job_id}")
async def job_status(job_id: str, session: AsyncSession = Depends(get_session)) -> JobOut:
    return JobOut.of(await get_job(session, job_id))


@router.get("/projects/{project_id}/jobs")
async def project_jobs(
    project_id: str, session: AsyncSession = Depends(get_session)
) -> list[JobOut]:
    await get_project(session, project_id)
    return [JobOut.of(row) for row in await list_jobs(session, project_id)]


@router.get("/jobs/{job_id}/output")
async def job_output(
    job_id: str,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> FileResponse:
    job = await get_job(session, job_id)
    if job.kind != "export" or job.status != "succeeded" or not job.output_key:
        raise Conflict("this job has no finished export", code="export_not_ready")
    path = deps.storage.response_path(job.output_key)
    if not path.exists():
        raise NotFound("export file is missing", code="export_missing")
    return FileResponse(path, media_type="video/mp4", filename=f"export-{job_id}.mp4")
