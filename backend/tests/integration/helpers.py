"""Small helpers for API-level tests."""

import asyncio
from typing import Any, Protocol

import httpx

from app.db.models import AssetRow
from app.domain.types import new_uuid
from tests.conftest import Harness


class ApiClient(Protocol):
    """Anything with an API client: the in-process `Harness`, or a live server
    (`tests/render_service`)."""

    client: httpx.AsyncClient


async def create_project(h: ApiClient, **body: Any) -> dict[str, Any]:
    response = await h.client.post("/projects", json={"name": "test", **body})
    assert response.status_code == 201, response.text
    project: dict[str, Any] = response.json()
    return project


async def insert_asset(
    h: Harness, project_id: str, duration_ms: int, has_audio: bool = True, *, has_video: bool = True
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
                width=1920 if has_video else 0,
                height=1080 if has_video else 0,
                fps_num=30 if has_video else 0,
                fps_den=1 if has_video else 0,
                has_audio=has_audio,
                has_video=has_video,
            )
        )
        await session.commit()
    return asset_id


async def edit(h: ApiClient, project_id: str, version: int, *operations: dict[str, Any]) -> Any:
    return await h.client.post(
        f"/projects/{project_id}/operations",
        json={"base_version": version, "operations": list(operations)},
    )


def op(name: str, **params: Any) -> dict[str, Any]:
    return {"op": name, "params": params}


def error_of(response: Any) -> dict[str, Any]:
    error: dict[str, Any] = response.json()["error"]
    return error


async def wait_for_job(h: ApiClient, job_id: str, timeout_s: float = 60) -> dict[str, Any]:
    """Poll GET /jobs/{id} until it is final (for jobs started as their own asyncio task)."""
    deadline = asyncio.get_running_loop().time() + timeout_s
    while True:
        job: dict[str, Any] = (await h.client.get(f"/jobs/{job_id}")).json()
        if job["status"] in ("succeeded", "failed"):
            return job
        if asyncio.get_running_loop().time() > deadline:
            raise AssertionError(f"job {job_id} still {job['status']} after {timeout_s} s")
        await asyncio.sleep(0.05)
