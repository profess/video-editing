"""Project and asset lookups shared by routes, the edit service, and job handlers."""

from sqlalchemy import select
from sqlalchemy.ext.asyncio import AsyncSession

from app.db.models import AssetRow, JobRow, ProjectRow
from app.domain.document import AssetInfo, ProjectDocument, ProjectSettings, new_document
from app.domain.types import AssetId, Ms, new_uuid
from app.errors import NotFound
from app.storage.base import Storage


async def create_project(session: AsyncSession, name: str, settings: ProjectSettings) -> ProjectRow:
    doc = new_document(settings, new_uuid(), new_uuid())
    row = ProjectRow(
        id=new_uuid(), name=name, document=doc.model_dump(mode="json"), version=1, history_head=0
    )
    session.add(row)
    await session.commit()
    return row


async def get_project(session: AsyncSession, project_id: str) -> ProjectRow:
    row = await session.get(ProjectRow, project_id, populate_existing=True)
    if row is None:
        raise NotFound(f"no project {project_id}", code="project_not_found")
    return row


async def list_projects(session: AsyncSession) -> list[ProjectRow]:
    result = await session.execute(select(ProjectRow).order_by(ProjectRow.updated_at.desc()))
    return list(result.scalars())


async def delete_project(session: AsyncSession, storage: Storage, project_id: str) -> None:
    row = await get_project(session, project_id)
    assets = await list_assets(session, project_id)
    jobs = (await session.execute(select(JobRow).where(JobRow.project_id == project_id))).scalars()
    output_keys = [job.output_key for job in jobs if job.output_key]
    await session.delete(row)
    await session.commit()
    for asset in assets:
        await storage.delete_prefix(f"media/{asset.id}")
    for key in output_keys:
        await storage.delete(key)


def document_of(row: ProjectRow) -> ProjectDocument:
    return ProjectDocument.model_validate(row.document)


async def list_assets(session: AsyncSession, project_id: str) -> list[AssetRow]:
    result = await session.execute(
        select(AssetRow).where(AssetRow.project_id == project_id).order_by(AssetRow.created_at)
    )
    return list(result.scalars())


async def get_asset(session: AsyncSession, asset_id: str) -> AssetRow:
    row = await session.get(AssetRow, asset_id)
    if row is None:
        raise NotFound(f"no asset {asset_id}", code="asset_not_found")
    return row


def asset_info(row: AssetRow) -> AssetInfo:
    return AssetInfo(
        id=AssetId(row.id),
        duration_ms=Ms(row.duration_ms),
        width=row.width,
        height=row.height,
        fps_num=row.fps_num,
        fps_den=row.fps_den,
        has_audio=row.has_audio,
        has_video=row.has_video,
        original_filename=row.original_filename,
    )


async def load_asset_infos(session: AsyncSession, project_id: str) -> dict[AssetId, AssetInfo]:
    return {AssetId(row.id): asset_info(row) for row in await list_assets(session, project_id)}
