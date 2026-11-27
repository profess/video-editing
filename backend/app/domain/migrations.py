"""Pure document schema migrations on raw JSON (plans/07-a1 §4.3).

Used once by Alembic revision 0003 to rewrite stored documents. The runtime only ever loads
the current schema; `ProjectDocument` refuses older versions.
"""

import copy
import uuid
from typing import Any

CURRENT_VERSION = 2

_TRACK_DEFAULTS = {"locked": False, "sync_lock": True}


def upgrade_v1_to_v2(raw: dict[str, Any]) -> dict[str, Any]:
    """v1 (one video + one text track) -> v2 (named video/overlay tracks). Returns a new dict."""
    doc = copy.deepcopy(raw)
    doc["schema_version"] = 2
    tracks: list[dict[str, Any]] = []
    for track in doc.get("tracks", []):
        if track.get("kind") == "video":
            tracks.append({**track, "name": "Main", **_TRACK_DEFAULTS})
        elif track.get("kind") == "text":
            items = [{"kind": "text", **item} for item in track.get("items", [])]
            tracks.append(
                {**track, "kind": "overlay", "name": "Text", **_TRACK_DEFAULTS, "items": items}
            )
        else:
            raise ValueError(f"unknown v1 track kind {track.get('kind')!r}")
    doc["tracks"] = tracks
    return doc


def downgrade_v2_to_v1(raw: dict[str, Any]) -> dict[str, Any]:
    """Lossy: keeps the main (first video) track and the topmost overlay track only."""
    doc = copy.deepcopy(raw)
    tracks = doc.get("tracks", [])
    video = next(t for t in tracks if t.get("kind") == "video")
    overlays = [t for t in tracks if t.get("kind") == "overlay"]
    strip = ("name", "locked", "sync_lock")
    v1_video = {k: v for k, v in video.items() if k not in strip}
    if overlays:
        overlay = overlays[-1]
        v1_text = {k: v for k, v in overlay.items() if k not in strip}
        v1_text["kind"] = "text"
        v1_text["items"] = [
            {k: v for k, v in item.items() if k != "kind"} for item in overlay.get("items", [])
        ]
    else:
        v1_text = {"id": str(uuid.uuid4()), "kind": "text", "items": []}
    ordered = sorted(
        [
            (tracks.index(video), v1_video),
            (tracks.index(overlays[-1]) if overlays else len(tracks), v1_text),
        ],
        key=lambda pair: pair[0],
    )
    doc["tracks"] = [track for _, track in ordered]
    doc["schema_version"] = 1
    return doc


def upgrade_document(raw: dict[str, Any]) -> dict[str, Any]:
    """Bring a stored document to the current schema; current documents come back unchanged."""
    version = raw.get("schema_version")
    if version == CURRENT_VERSION:
        return raw
    if version == 1:
        return upgrade_v1_to_v2(raw)
    raise ValueError(f"unsupported document schema_version {version!r}")
