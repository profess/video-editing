"""Projects and assets routes (plan §5.2)."""

from fastapi import APIRouter, Depends, Request, Response, UploadFile
from fastapi.responses import FileResponse
from pydantic import ValidationError
from sqlalchemy import text
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.schemas import AssetOut, ProjectCreate, ProjectOut, ProjectSummary
from app.deps import AppDeps, get_deps, get_session
from app.domain.document import ProjectSettings
from app.errors import FileTooLarge, NotFound, Unprocessable
from app.services import projects as project_service
from app.services.assets import ingest_upload

router = APIRouter()

MULTIPART_OVERHEAD_BYTES = 1024 * 1024


@router.get("/health")
async def health(session: AsyncSession = Depends(get_session)) -> dict[str, str]:
    await session.execute(text("SELECT 1"))
    return {"status": "ok", "db": "ok"}


@router.post("/projects", status_code=201)
async def create_project(
    body: ProjectCreate, session: AsyncSession = Depends(get_session)
) -> ProjectOut:
    try:
        settings = ProjectSettings(width=body.width, height=body.height, fps=body.fps)
    except ValidationError as err:
        message = err.errors()[0]["msg"]
        code = "settings_too_heavy" if "settings_too_heavy" in message else "request_invalid"
        raise Unprocessable(message, code=code) from err
    row = await project_service.create_project(session, body.name, settings)
    return ProjectOut.of(row)


@router.get("/projects")
async def list_projects(session: AsyncSession = Depends(get_session)) -> list[ProjectSummary]:
    return [
        ProjectSummary(id=r.id, name=r.name, version=r.version, updated_at=r.updated_at)
        for r in await project_service.list_projects(session)
    ]


@router.get("/projects/{project_id}")
async def get_project(project_id: str, session: AsyncSession = Depends(get_session)) -> ProjectOut:
    return ProjectOut.of(await project_service.get_project(session, project_id))


@router.delete("/projects/{project_id}", status_code=204)
async def delete_project(
    project_id: str,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> Response:
    await project_service.delete_project(session, deps.storage, project_id)
    return Response(status_code=204)


@router.post("/projects/{project_id}/assets", status_code=201)
async def upload_asset(
    project_id: str,
    file: UploadFile,
    request: Request,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> AssetOut:
    limit = deps.settings.max_upload_bytes
    declared = request.headers.get("content-length")
    if declared and declared.isdigit() and int(declared) > limit + MULTIPART_OVERHEAD_BYTES:
        raise FileTooLarge(f"file exceeds the {limit} byte limit", {"max_bytes": limit})
    row = await ingest_upload(
        session, deps.storage, project_id, file, limit, deps.settings.ffprobe_bin
    )
    return AssetOut.of(row)


@router.get("/projects/{project_id}/assets")
async def list_assets(
    project_id: str, session: AsyncSession = Depends(get_session)
) -> list[AssetOut]:
    await project_service.get_project(session, project_id)
    return [AssetOut.of(r) for r in await project_service.list_assets(session, project_id)]


@router.get("/assets/{asset_id}")
async def get_asset(asset_id: str, session: AsyncSession = Depends(get_session)) -> AssetOut:
    return AssetOut.of(await project_service.get_asset(session, asset_id))


@router.get("/assets/{asset_id}/file")
async def get_asset_file(
    asset_id: str,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> FileResponse:
    row = await project_service.get_asset(session, asset_id)
    path = deps.storage.response_path(row.original_key)
    if not path.exists():
        raise NotFound("asset file is missing", code="asset_not_found")
    return FileResponse(path, filename=row.original_filename)
