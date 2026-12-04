"""Routes for the renderer service, not for the editor (plans/07-a2 §2.6). Left out of the
OpenAPI schema; unauthenticated like the rest of the POC API (open decision B1)."""

from collections.abc import AsyncIterator

from fastapi import APIRouter, Depends, Request, Response
from sqlalchemy.ext.asyncio import AsyncSession

from app.deps import AppDeps, get_deps, get_session
from app.errors import Conflict
from app.jobs.runner import get_job

router = APIRouter(include_in_schema=False)

MAX_EXPORT_BYTES = 20 * 1024**3


@router.put("/internal/exports/{job_id}/output", status_code=204)
async def upload_export_output(
    job_id: str,
    request: Request,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> Response:
    """The renderer uploads a finished export here; a retry overwrites."""
    job = await get_job(session, job_id)
    if job.kind != "export":
        raise Conflict("this job is not an export", code="not_export")
    if job.status != "running":
        raise Conflict("this export is not running", code="not_running")

    async def body() -> AsyncIterator[bytes]:
        async for chunk in request.stream():
            yield chunk

    await deps.storage.write_stream(f"exports/{job_id}.mp4", body(), MAX_EXPORT_BYTES)
    return Response(status_code=204)
