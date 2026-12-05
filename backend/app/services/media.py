"""Derived media workflows (plan 07-a3 §4.3): start the media job, read statuses and layer
data, write layer results, and find assets that still need their layers (startup backfill).
The transcoding itself lives in media/transcode.py."""

from collections.abc import Iterable, Sequence
from typing import Any, cast

from pydantic import BaseModel
from sqlalchemy import delete, select
from sqlalchemy.dialects.mysql import insert
from sqlalchemy.exc import IntegrityError
from sqlalchemy.ext.asyncio import AsyncSession

from app.db.models import AssetRow, JobRow, MediaRow, utcnow
from app.db.session import SessionFactory
from app.domain.media import (
    MEDIA_LAYERS,
    IntermediateData,
    MediaLayerName,
    MediaStatus,
    ProxyData,
)
from app.errors import Conflict, NotFound
from app.jobs.runner import create_job
from app.media.transcode import VERSIONS
from app.services.projects import get_asset

MAX_ERROR_CHARS = 1000
DATA_MODELS: dict[MediaLayerName, type[BaseModel]] = {
    "proxy": ProxyData,
    "intermediate": IntermediateData,
}


def ordered(layers: Iterable[str]) -> list[MediaLayerName]:
    """The requested layers in run order, without duplicates."""
    wanted = set(layers)
    return [layer for layer in MEDIA_LAYERS if layer in wanted]


async def start_media(
    session: AsyncSession, asset: AssetRow, layers: Sequence[MediaLayerName]
) -> JobRow:
    """Mark the layers pending and create the media job (the caller schedules it)."""
    await session.execute(
        delete(MediaRow).where(MediaRow.asset_id == asset.id, MediaRow.layer.in_(list(layers)))
    )
    for layer in layers:
        session.add(MediaRow(asset_id=asset.id, layer=layer, status="pending", version=0))
    return await create_job(
        session, asset.project_id, "media", {"asset_id": asset.id, "layers": list(layers)}
    )


async def active_media_job(session: AsyncSession, asset_id: str) -> JobRow | None:
    result = await session.execute(
        select(JobRow).where(
            JobRow.kind == "media",
            JobRow.status.in_(["queued", "running"]),
            JobRow.input["asset_id"].as_string() == asset_id,
        )
    )
    return result.scalars().first()


async def request_media(
    session: AsyncSession, asset_id: str, layers: Sequence[MediaLayerName] | None
) -> JobRow:
    """Rebuild the given layers (default: both). Refused while a media job for the asset runs."""
    asset = await get_asset(session, asset_id)
    if await active_media_job(session, asset_id) is not None:
        raise Conflict("this asset's media is already being built", code="media_busy")
    return await start_media(session, asset, ordered(layers) if layers else list(MEDIA_LAYERS))


async def _rows(session: AsyncSession, asset_ids: Sequence[str]) -> list[MediaRow]:
    if not asset_ids:
        return []
    result = await session.execute(select(MediaRow).where(MediaRow.asset_id.in_(list(asset_ids))))
    return list(result.scalars())


async def media_statuses(
    session: AsyncSession, asset_ids: Sequence[str]
) -> dict[str, dict[MediaLayerName, MediaStatus]]:
    """Every asset gets both layers; a layer with no row reads as pending."""
    statuses: dict[str, dict[MediaLayerName, MediaStatus]] = {
        asset_id: dict.fromkeys(MEDIA_LAYERS, "pending") for asset_id in asset_ids
    }
    for row in await _rows(session, asset_ids):
        statuses[row.asset_id][cast(MediaLayerName, row.layer)] = cast(MediaStatus, row.status)
    return statuses


async def check_export_media(session: AsyncSession, asset_ids: Sequence[str]) -> None:
    """Reject an export before queuing if any used intermediate is unavailable."""
    statuses = await media_statuses(session, asset_ids)
    failed = [asset_id for asset_id in asset_ids if statuses[asset_id]["intermediate"] == "failed"]
    if failed:
        raise Conflict(
            "some media could not be prepared for export",
            code="media_failed",
            details={"assets": failed},
        )
    waiting = [asset_id for asset_id in asset_ids if statuses[asset_id]["intermediate"] != "ready"]
    if waiting:
        raise Conflict(
            "some media is still being prepared for export",
            code="media_not_ready",
            details={"assets": waiting},
        )


async def ready_proxies(
    session: AsyncSession, asset_ids: Sequence[str]
) -> dict[str, tuple[ProxyData, int]]:
    """Each ready proxy's data and version; assets without a ready proxy are absent."""
    return {
        row.asset_id: (ProxyData.model_validate(row.data), row.version)
        for row in await _rows(session, asset_ids)
        if row.layer == "proxy" and row.status == "ready" and row.data is not None
    }


async def load_media(session: AsyncSession, asset_id: str, layer: MediaLayerName) -> Any:
    """The layer's data model, or None unless the layer is ready."""
    row = await session.get(MediaRow, (asset_id, layer), populate_existing=True)
    if row is None or row.status != "ready" or row.data is None:
        return None
    return DATA_MODELS[layer].model_validate(row.data)


async def ready_media_or_404(session: AsyncSession, asset_id: str, layer: MediaLayerName) -> Any:
    await get_asset(session, asset_id)
    data = await load_media(session, asset_id, layer)
    if data is None:
        raise NotFound(f"the {layer} of this asset is not ready", code="media_not_ready")
    return data


async def set_media(
    session_factory: SessionFactory,
    asset_id: str,
    layer: MediaLayerName,
    status: MediaStatus,
    *,
    data: BaseModel | None = None,
    error: str | None = None,
    version: int | None = None,
) -> None:
    """Upsert one layer's status (own short session; never held across a transcode). Does
    nothing if the asset was deleted meanwhile."""
    values: dict[str, Any] = {
        "status": status,
        "error": error[:MAX_ERROR_CHARS] if error else None,
        "data": data.model_dump(mode="json") if data is not None else None,
        "updated_at": utcnow(),
    }
    if version is not None:
        values["version"] = version
    statement = insert(MediaRow).values(asset_id=asset_id, layer=layer, **{"version": 0, **values})
    async with session_factory() as session:
        try:
            await session.execute(statement.on_duplicate_key_update(**values))
            await session.commit()
        except IntegrityError:  # the asset is gone (FK): nothing to record
            await session.rollback()


def layer_outdated(status: str, version: int, layer: MediaLayerName) -> bool:
    """A ready layer built by an older recipe than the current one (plans/07-a4-0)."""
    return status == "ready" and version < VERSIONS[layer]


async def assets_needing_media(
    session: AsyncSession,
) -> list[tuple[AssetRow, list[MediaLayerName]]]:
    """Assets with a layer that has no row, was left pending/running (by a restart), or is
    ready but older than its current version, with those layers. Failed layers and current
    ready ones are left alone."""
    assets = list((await session.execute(select(AssetRow))).scalars())
    done: dict[str, set[str]] = {}
    for row in await _rows(session, [a.id for a in assets]):
        layer = cast(MediaLayerName, row.layer)
        if row.status == "failed" or (
            row.status == "ready" and not layer_outdated(row.status, row.version, layer)
        ):
            done.setdefault(row.asset_id, set()).add(layer)
    needing = []
    for asset in assets:
        missing = [layer for layer in MEDIA_LAYERS if layer not in done.get(asset.id, set())]
        if missing:
            needing.append((asset, missing))
    return needing


async def queue_missing_media(session_factory: SessionFactory) -> list[str]:
    """Startup backfill: one media job per asset that still needs layers (missing,
    interrupted, or outdated). Returns the job ids (the caller schedules them)."""
    async with session_factory() as session:
        jobs = [
            await start_media(session, asset, layers)
            for asset, layers in await assets_needing_media(session)
        ]
        return [job.id for job in jobs]
