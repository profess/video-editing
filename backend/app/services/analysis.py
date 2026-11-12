"""Footage index workflows (plan 03 §4.4-4.5): start analysis, read statuses and indexes,
write layer results, and recover after a restart. Analyzers themselves live in media/analysis.
"""

from collections.abc import Iterable, Sequence
from typing import Any, cast

from pydantic import BaseModel
from sqlalchemy import delete, select, update
from sqlalchemy.ext.asyncio import AsyncSession

from app.db.models import AnalysisRow, AssetRow, JobRow, utcnow
from app.db.session import SessionFactory
from app.domain.footage import (
    LAYERS,
    CaptionsData,
    FootageIndex,
    LayerName,
    LayerStatus,
    Shot,
    ShotsData,
    SilencesData,
    TranscriptData,
)
from app.domain.types import AssetId
from app.errors import Conflict, Unprocessable
from app.jobs.runner import create_job
from app.services.projects import get_asset

MAX_ERROR_CHARS = 500


def ordered(layers: Iterable[str]) -> list[LayerName]:
    """The requested layers in run order, without duplicates or unknown names."""
    wanted = set(layers)
    return [layer for layer in LAYERS if layer in wanted]


async def start_analysis(
    session: AsyncSession, asset: AssetRow, layers: Sequence[LayerName]
) -> JobRow:
    """Mark the layers pending and create the analyze job (the caller schedules it)."""
    await session.execute(
        delete(AnalysisRow).where(
            AnalysisRow.asset_id == asset.id, AnalysisRow.layer.in_(list(layers))
        )
    )
    for layer in layers:
        session.add(
            AnalysisRow(asset_id=asset.id, layer=layer, status="pending", analyzer_version=0)
        )
    return await create_job(
        session, asset.project_id, "analyze", {"asset_id": asset.id, "layers": list(layers)}
    )


async def active_analysis_job(session: AsyncSession, asset_id: str) -> JobRow | None:
    result = await session.execute(
        select(JobRow).where(
            JobRow.kind == "analyze",
            JobRow.status.in_(["queued", "running"]),
            JobRow.input["asset_id"].as_string() == asset_id,
        )
    )
    return result.scalars().first()


async def request_analysis(
    session: AsyncSession, asset_id: str, layers: Sequence[str] | None, force: bool
) -> JobRow:
    """Re-analyze an asset: the given layers, all of them (`force`), or by default every
    layer that failed or was never analyzed."""
    asset = await get_asset(session, asset_id)
    if await active_analysis_job(session, asset_id) is not None:
        raise Conflict("this asset is already being analyzed", code="analysis_running")
    if layers:
        chosen = ordered(layers)
    elif force:
        chosen = list(LAYERS)
    else:
        statuses = (await analysis_statuses(session, [asset_id]))[asset_id]
        missing = await _layers_without_rows(session, asset_id)
        chosen = [layer for layer in LAYERS if statuses[layer] == "failed" or layer in missing]
    if not chosen:
        raise Unprocessable(
            "nothing to re-analyze: no layer failed (use force to redo all)",
            code="nothing_to_analyze",
        )
    return await start_analysis(session, asset, chosen)


async def _layers_without_rows(session: AsyncSession, asset_id: str) -> set[str]:
    result = await session.execute(
        select(AnalysisRow.layer).where(AnalysisRow.asset_id == asset_id)
    )
    return {str(layer) for layer in LAYERS} - set(result.scalars())


async def _rows(session: AsyncSession, asset_ids: Sequence[str]) -> list[AnalysisRow]:
    if not asset_ids:
        return []
    result = await session.execute(
        select(AnalysisRow).where(AnalysisRow.asset_id.in_(list(asset_ids)))
    )
    return list(result.scalars())


async def analysis_statuses(
    session: AsyncSession, asset_ids: Sequence[str]
) -> dict[str, dict[LayerName, LayerStatus]]:
    """Every asset gets all four layers; a layer with no row (assets uploaded before the
    index existed) is reported as pending."""
    statuses: dict[str, dict[LayerName, LayerStatus]] = {
        asset_id: dict.fromkeys(LAYERS, "pending") for asset_id in asset_ids
    }
    for row in await _rows(session, asset_ids):
        statuses[row.asset_id][cast(LayerName, row.layer)] = cast(LayerStatus, row.status)
    return statuses


async def asset_index(session: AsyncSession, asset_id: str) -> dict[str, Any]:
    """The source-time index of one asset, per layer: {status, error, data}."""
    await get_asset(session, asset_id)
    layers: dict[str, dict[str, Any]] = {
        layer: {"status": "pending", "error": None, "data": None} for layer in LAYERS
    }
    for row in await _rows(session, [asset_id]):
        layers[row.layer] = {"status": row.status, "error": row.error, "data": row.data}
    return {"asset_id": asset_id, "layers": layers}


def _data(row: AnalysisRow | None, model: type[BaseModel]) -> Any:
    if row is None or row.status != "ready" or row.data is None:
        return None
    return model.model_validate(row.data)


async def load_indexes(
    session: AsyncSession, assets: Sequence[AssetRow]
) -> dict[AssetId, FootageIndex]:
    """The agent's view of each asset's index, with captions merged into the shots."""
    by_asset: dict[str, dict[str, AnalysisRow]] = {a.id: {} for a in assets}
    for row in await _rows(session, [a.id for a in assets]):
        by_asset[row.asset_id][row.layer] = row
    indexes: dict[AssetId, FootageIndex] = {}
    for asset in assets:
        rows = by_asset[asset.id]
        shots_data: ShotsData | None = _data(rows.get("shots"), ShotsData)
        captions: CaptionsData | None = _data(rows.get("captions"), CaptionsData)
        shots: list[Shot] | None = None
        if shots_data is not None:
            texts = captions.captions if captions is not None else []
            shots = [
                shot.model_copy(update={"caption": texts[i] if i < len(texts) else None})
                for i, shot in enumerate(shots_data.items)
            ]
        indexes[AssetId(asset.id)] = FootageIndex(
            asset_id=AssetId(asset.id),
            filename=asset.original_filename,
            silences=_data(rows.get("silences"), SilencesData),
            transcript=_data(rows.get("transcript"), TranscriptData),
            shots=shots,
            status={
                layer: cast(LayerStatus, rows[layer].status) if layer in rows else "pending"
                for layer in LAYERS
            },
        )
    return indexes


async def load_layer_data(
    session_factory: SessionFactory, asset_id: str, layer: LayerName, model: type[BaseModel]
) -> Any:
    """A ready layer's data, or None."""
    async with session_factory() as session:
        row = await session.get(AnalysisRow, (asset_id, layer), populate_existing=True)
        return _data(row, model)


async def set_layer(
    session_factory: SessionFactory,
    asset_id: str,
    layer: LayerName,
    status: LayerStatus,
    *,
    data: BaseModel | None = None,
    error: str | None = None,
    version: int | None = None,
) -> None:
    """Write one layer's status (own short session; never held across analysis work)."""
    values: dict[str, Any] = {
        "status": status,
        "error": error[:MAX_ERROR_CHARS] if error else None,
        "data": data.model_dump(mode="json") if data is not None else None,
        "updated_at": utcnow(),
    }
    if version is not None:
        values["analyzer_version"] = version
    async with session_factory() as session:
        await session.execute(
            update(AnalysisRow)
            .where(AnalysisRow.asset_id == asset_id, AnalysisRow.layer == layer)
            .values(**values)
        )
        await session.commit()


async def fail_interrupted_analyses(session_factory: SessionFactory) -> int:
    """On startup: layers left pending/running belong to jobs that can no longer finish
    (those jobs are failed by fail_interrupted_jobs)."""
    async with session_factory() as session:
        result = await session.execute(
            update(AnalysisRow)
            .where(AnalysisRow.status.in_(["pending", "running"]))
            .values(status="failed", error="interrupted by a server restart", updated_at=utcnow())
        )
        await session.commit()
        return int(result.rowcount)  # type: ignore[attr-defined]
