"""Projects and assets routes (plan §5.2), including derived media (plan 07-a3 §4.4)."""

from typing import Any

from fastapi import APIRouter, BackgroundTasks, Depends, Request, Response, UploadFile
from fastapi.responses import FileResponse
from pydantic import ValidationError
from sqlalchemy import text
from sqlalchemy.ext.asyncio import AsyncSession

from app.api.schemas import (
    AnalyzeRequest,
    AssetIndexOut,
    AssetOut,
    JobAccepted,
    MediaRequest,
    ProjectCreate,
    ProjectOut,
    ProjectSummary,
)
from app.deps import AppDeps, get_deps, get_session
from app.domain.document import ProjectSettings
from app.domain.footage import LAYERS
from app.domain.media import MEDIA_LAYERS, MediaLayerName
from app.errors import FileTooLarge, NotFound, Unprocessable
from app.services import analysis as analysis_service
from app.services import media as media_service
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
    background: BackgroundTasks,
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
    job = await analysis_service.start_analysis(session, row, LAYERS)
    background.add_task(deps.runner.run, job.id)
    media_job = await media_service.start_media(session, row, MEDIA_LAYERS)
    # Its own task, not BackgroundTasks (which would run it only after the analyze job).
    deps.start_background(deps.runner.run(media_job.id))
    return AssetOut.of(
        row, dict.fromkeys(LAYERS, "pending"), dict.fromkeys(MEDIA_LAYERS, "pending")
    )


@router.get("/projects/{project_id}/assets")
async def list_assets(
    project_id: str, session: AsyncSession = Depends(get_session)
) -> list[AssetOut]:
    await project_service.get_project(session, project_id)
    rows = await project_service.list_assets(session, project_id)
    ids = [r.id for r in rows]
    statuses = await analysis_service.analysis_statuses(session, ids)
    media = await media_service.media_statuses(session, ids)
    proxies = await media_service.ready_proxies(session, ids)
    return [AssetOut.of(r, statuses[r.id], media[r.id], proxies.get(r.id)) for r in rows]


@router.get("/assets/{asset_id}")
async def get_asset(asset_id: str, session: AsyncSession = Depends(get_session)) -> AssetOut:
    row = await project_service.get_asset(session, asset_id)
    statuses = await analysis_service.analysis_statuses(session, [row.id])
    media = await media_service.media_statuses(session, [row.id])
    proxies = await media_service.ready_proxies(session, [row.id])
    return AssetOut.of(row, statuses[row.id], media[row.id], proxies.get(row.id))


@router.get("/assets/{asset_id}/index")
async def get_asset_index(
    asset_id: str, session: AsyncSession = Depends(get_session)
) -> AssetIndexOut:
    return AssetIndexOut.model_validate(await analysis_service.asset_index(session, asset_id))


@router.post("/assets/{asset_id}/analyze", status_code=202)
async def analyze_asset(
    asset_id: str,
    background: BackgroundTasks,
    body: AnalyzeRequest | None = None,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> JobAccepted:
    body = body or AnalyzeRequest()
    job = await analysis_service.request_analysis(session, asset_id, body.layers, body.force)
    background.add_task(deps.runner.run, job.id)
    return JobAccepted(job_id=job.id)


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


@router.post("/assets/{asset_id}/media", status_code=202)
async def rebuild_media(
    asset_id: str,
    body: MediaRequest | None = None,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> JobAccepted:
    layers = (body or MediaRequest()).layers
    job = await media_service.request_media(session, asset_id, layers)
    deps.start_background(deps.runner.run(job.id))
    return JobAccepted(job_id=job.id)


def _media_file(deps: AppDeps, key: str) -> FileResponse:
    path = deps.storage.response_path(key)
    if not path.exists():
        raise NotFound("the media file is missing", code="media_not_ready")
    media_type = {".wav": "audio/wav", ".m4a": "audio/mp4"}.get(key[key.rfind(".") :], "video/mp4")
    return FileResponse(path, media_type=media_type)


async def _ready(session: AsyncSession, asset_id: str, layer: MediaLayerName) -> Any:
    return await media_service.ready_media_or_404(session, asset_id, layer)


@router.get("/assets/{asset_id}/proxy")
async def get_proxy(
    asset_id: str,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> FileResponse:
    """The low-res preview copy (range requests supported)."""
    return _media_file(deps, (await _ready(session, asset_id, "proxy")).key)


@router.get("/assets/{asset_id}/intermediate/video")
async def get_intermediate_video(
    asset_id: str,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> FileResponse:
    """The full-quality, browser-decodable copy the export renderer reads."""
    data = await _ready(session, asset_id, "intermediate")
    if data.video_key is None:
        raise NotFound("this asset has no video", code="no_video")
    return _media_file(deps, data.video_key)


@router.get("/assets/{asset_id}/intermediate/audio")
async def get_intermediate_audio(
    asset_id: str,
    session: AsyncSession = Depends(get_session),
    deps: AppDeps = Depends(get_deps),
) -> FileResponse:
    """The intermediate's 16-bit PCM WAV sidecar."""
    data = await _ready(session, asset_id, "intermediate")
    if data.audio_key is None:
        raise NotFound("this asset has no audio", code="no_audio")
    return _media_file(deps, data.audio_key)
