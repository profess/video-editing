"""Build the renderer request for an export (plans/07-a2 §2.6). Pure: no I/O."""

from collections.abc import Mapping
from typing import Any

from app.domain.document import AssetInfo, ProjectDocument
from app.domain.media import IntermediateData
from app.domain.types import AssetId


def assets_for_export(doc: ProjectDocument) -> set[AssetId]:
    """Every asset used by a clip on a video or audio track."""
    return {clip.asset_id for track in doc.clip_tracks for clip in track.clips}


def render_payload(
    doc: ProjectDocument,
    intermediates: Mapping[AssetId, IntermediateData],
    assets: Mapping[AssetId, AssetInfo],
    backend_url: str,
    job_id: str,
) -> dict[str, Any]:
    """The `POST /renders` body: the document, each used asset's facts and media URLs (the
    intermediate's own size and rate), and where to upload the result."""
    base = backend_url.rstrip("/")
    facts: dict[str, Any] = {}
    for asset_id in sorted(assets_for_export(doc)):
        data = intermediates[asset_id]
        info = assets[asset_id]
        entry: dict[str, Any] = {
            "rate_num": data.fps_num,
            "rate_den": data.fps_den,
            "frame_count": data.frame_count,
            "width": data.width,
            "height": data.height,
            "has_video": info.has_video and data.video_key is not None,
            "has_audio": info.has_audio and data.audio_key is not None,
        }
        if data.video_key is not None:
            entry["video_url"] = f"{base}/assets/{asset_id}/intermediate/video"
        if data.audio_key is not None:
            entry["audio_url"] = f"{base}/assets/{asset_id}/intermediate/audio"
        facts[asset_id] = entry
    return {
        "document": doc.model_dump(mode="json"),
        "assets": facts,
        "output": {"upload_url": f"{base}/internal/exports/{job_id}/output"},
    }
