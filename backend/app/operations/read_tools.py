"""Read-only tools for the agent: they return data and never change the document (plan §3.4)."""

from typing import Any

from pydantic import BaseModel, Field

from app.domain.document import AssetInfo, ProjectDocument
from app.domain.notation import format_track
from app.domain.types import AssetId
from app.operations.registry import EditContext, OperationError, operation


def asset_view(asset: AssetInfo) -> dict[str, Any]:
    return {
        "asset_id": asset.id,
        "filename": asset.original_filename,
        "duration_ms": asset.duration_ms,
        "width": asset.width,
        "height": asset.height,
        "fps": round(asset.fps, 3),
        "has_audio": asset.has_audio,
        "has_video": asset.has_video,
    }


def project_view(doc: ProjectDocument) -> dict[str, Any]:
    """The agent's view of a project: readable notation plus exact ids and ms values.
    Shows the main track and the default overlay track, as before multi-track (07-a1 §4.8)."""
    main = doc.main_track
    overlay = doc.default_overlay_track
    texts = overlay.items if overlay is not None else []
    timeline = f"video: {format_track(main)}\ntext: {format_track(overlay) if overlay else ''}"
    return {
        "settings": doc.settings.model_dump(),
        "duration_ms": doc.duration_ms,
        "timeline": timeline.rstrip(),
        "clips": [
            {
                "clip_id": c.id,
                "asset_id": c.asset_id,
                "timeline_start_ms": c.timeline_start_ms,
                "timeline_end_ms": c.timeline_end_ms,
                "source_in_ms": c.source_in_ms,
                "source_out_ms": c.source_out_ms,
            }
            for c in main.clips
        ],
        "texts": [
            {
                "text_id": t.id,
                "text": t.text,
                "timeline_start_ms": t.timeline_start_ms,
                "timeline_end_ms": t.timeline_end_ms,
                "style": t.style.model_dump(),
            }
            for t in texts
        ],
    }


class GetProjectParams(BaseModel):
    """Return the current project: settings, duration, and every clip and text item with
    ids and times in ms."""


@operation("get_project", GetProjectParams, mutates=False)
def get_project(doc: ProjectDocument, p: GetProjectParams, ctx: EditContext) -> dict[str, Any]:
    return project_view(doc)


class GetMediaInfoParams(BaseModel):
    """Return an asset's duration, resolution, frame rate, and whether it has audio."""

    asset_id: AssetId = Field(description="Id of the asset.")


@operation("get_media_info", GetMediaInfoParams, mutates=False)
def get_media_info(doc: ProjectDocument, p: GetMediaInfoParams, ctx: EditContext) -> dict[str, Any]:
    asset = ctx.assets.get(p.asset_id)
    if asset is None:
        raise OperationError(
            "get_media_info", "asset_not_found", f"no asset {p.asset_id}", "asset_id"
        )
    return asset_view(asset)


class ListAssetsParams(BaseModel):
    """List every uploaded asset in the project's media library."""


@operation("list_assets", ListAssetsParams, mutates=False)
def list_assets(
    doc: ProjectDocument, p: ListAssetsParams, ctx: EditContext
) -> list[dict[str, Any]]:
    return [asset_view(a) for a in ctx.assets.values()]
