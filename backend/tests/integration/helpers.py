"""Small helpers for API-level tests."""

from typing import Any

from app.db.models import AssetRow
from app.domain.types import new_uuid
from tests.conftest import Harness


async def create_project(h: Harness, **body: Any) -> dict[str, Any]:
    response = await h.client.post("/projects", json={"name": "test", **body})
    assert response.status_code == 201, response.text
    project: dict[str, Any] = response.json()
    return project


async def insert_asset(
    h: Harness, project_id: str, duration_ms: int, has_audio: bool = True
) -> str:
    """An asset row without a real file: enough for editing, not for exporting."""
    asset_id = new_uuid()
    async with h.session_factory() as session:
        session.add(
            AssetRow(
                id=asset_id,
                project_id=project_id,
                original_filename=f"{asset_id}.mp4",
                original_key=f"media/{asset_id}/original.mp4",
                size_bytes=1,
                duration_ms=duration_ms,
                width=1920,
                height=1080,
                fps_num=30,
                fps_den=1,
                has_audio=has_audio,
            )
        )
        await session.commit()
    return asset_id


async def edit(h: Harness, project_id: str, version: int, *operations: dict[str, Any]) -> Any:
    return await h.client.post(
        f"/projects/{project_id}/operations",
        json={"base_version": version, "operations": list(operations)},
    )


def op(name: str, **params: Any) -> dict[str, Any]:
    return {"op": name, "params": params}


def error_of(response: Any) -> dict[str, Any]:
    error: dict[str, Any] = response.json()["error"]
    return error
