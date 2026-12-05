"""Exports through the renderer service (plans/07-a2 §2.6) with a fake renderer client, plus the
internal upload route and /capabilities."""

from pathlib import Path
from typing import Any

import pytest

from app.domain.media import IntermediateData
from app.render.client import RendererUnavailable, RenderNotFound, RenderStatus
from app.services.media import set_media
from tests.conftest import Harness
from tests.integration.helpers import create_project, edit, error_of, insert_asset, op
from tests.support.dsl import s
from tests.support.media import make_clip, needs_ffmpeg


def intermediate(asset_id: str) -> IntermediateData:
    return IntermediateData(
        video_key=f"media/{asset_id}/intermediate.mp4",
        audio_key=f"media/{asset_id}/intermediate.wav",
        width=1920,
        height=1080,
        fps_num=30,
        fps_den=1,
        frame_count=60,
        size_bytes=10,
    )


async def project_with_clip(h: Harness, ready: str | None = "ready") -> tuple[str, str]:
    project = await create_project(h)
    asset_id = await insert_asset(h, project["id"], s(2))
    response = await edit(h, project["id"], 1, op("add_clip", asset_id=asset_id))
    assert response.status_code == 200, response.text
    if ready == "ready":
        await set_media(
            h.session_factory, asset_id, "intermediate", "ready", data=intermediate(asset_id)
        )
    elif ready is not None:
        await set_media(h.session_factory, asset_id, "intermediate", ready)
    return project["id"], asset_id


async def export(h: Harness, project_id: str) -> dict[str, Any]:
    response = await h.client.post(f"/projects/{project_id}/exports", json={"base_version": 2})
    assert response.status_code == 202, response.text
    job: dict[str, Any] = (await h.client.get(f"/jobs/{response.json()['job_id']}")).json()
    return job


@pytest.mark.parametrize(
    ("ready", "code"),
    [(None, "media_not_ready"), ("running", "media_not_ready"), ("failed", "media_failed")],
)
async def test_intermediates_must_be_ready(harness: Harness, ready: str | None, code: str) -> None:
    project_id, asset_id = await project_with_clip(harness, ready)
    response = await harness.client.post(
        f"/projects/{project_id}/exports", json={"base_version": 2}
    )
    assert response.status_code == 409
    assert error_of(response)["code"] == code
    assert error_of(response)["details"] == {"assets": [asset_id]}
    assert (await harness.client.get(f"/projects/{project_id}/jobs")).json() == []
    assert harness.renderer.starts == []


async def test_too_long_before_queue(harness: Harness) -> None:
    project_id, _ = await project_with_clip(harness)
    harness.settings.render_max_duration_ms = 1000
    response = await harness.client.post(
        f"/projects/{project_id}/exports", json={"base_version": 2}
    )
    assert response.status_code == 409
    assert error_of(response)["code"] == "too_long"
    assert (await harness.client.get(f"/projects/{project_id}/jobs")).json() == []


async def test_the_payload_points_the_renderer_at_this_backend(harness: Harness) -> None:
    project_id, asset_id = await project_with_clip(harness)
    harness.renderer.statuses = [RenderStatus("failed", 0.2, "decode_failed", "bad frame")]
    job = await export(harness, project_id)
    assert job["error"]["code"] == "render_failed"
    assert job["error"]["details"] == {"code": "decode_failed"}
    (payload,) = harness.renderer.starts
    base = harness.settings.backend_internal_url
    assert (
        payload["assets"][asset_id]["video_url"] == f"{base}/assets/{asset_id}/intermediate/video"
    )
    assert payload["output"]["upload_url"] == f"{base}/internal/exports/{job['id']}/output"
    assert payload["document"]["tracks"][0]["clips"][0]["asset_id"] == asset_id


@pytest.mark.parametrize(
    ("busy", "statuses", "code"),
    [
        (99, [RenderStatus("running", 0)], "renderer_busy"),
        (0, [RenderNotFound("r1")], "render_lost"),
        (0, [RendererUnavailable("down")], "renderer_unavailable"),
    ],
    ids=["busy for too long", "lost", "unreachable"],
)
async def test_renderer_trouble(
    harness: Harness, busy: int, statuses: list[Any], code: str
) -> None:
    project_id, _ = await project_with_clip(harness)
    harness.renderer.busy = busy
    harness.renderer.statuses = statuses
    job = await export(harness, project_id)
    assert job["error"]["code"] == code


async def test_renderer_refused_at_start(harness: Harness) -> None:
    project_id, _ = await project_with_clip(harness)

    async def unavailable(_payload: dict[str, Any]) -> None:
        raise RendererUnavailable("connection refused")

    harness.renderer.on_start = unavailable
    job = await export(harness, project_id)
    assert job["error"]["code"] == "renderer_unavailable"
    assert len(harness.renderer.starts) == 1


async def test_success_without_an_upload_fails(harness: Harness) -> None:
    project_id, _ = await project_with_clip(harness)
    job = await export(harness, project_id)
    assert (job["status"], job["error"]["code"]) == ("failed", "render_failed")


@needs_ffmpeg
async def test_a_render_that_uploads_its_output_succeeds(harness: Harness, tmp_path: Path) -> None:
    """Busy once, then the fake uploads a real MP4 through the internal route."""
    project_id, _ = await project_with_clip(harness)
    output = make_clip(tmp_path / "out.mp4", seconds=2)

    async def upload(payload: dict[str, Any]) -> None:
        path = payload["output"]["upload_url"].removeprefix(harness.settings.backend_internal_url)
        response = await harness.client.put(path, content=output.read_bytes())
        assert response.status_code == 204, response.text

    harness.renderer.busy = 1
    harness.renderer.on_start = upload
    harness.renderer.statuses = [RenderStatus("running", 0.5), RenderStatus("succeeded", 1.0)]
    harness.settings.render_busy_wait_s = 5
    job = await export(harness, project_id)
    assert job["status"] == "succeeded", job
    assert job["result"]["renderer"] == "compositor" and job["result"]["duration_ms"] == 2000
    download = await harness.client.get(f"/jobs/{job['id']}/output")
    assert download.content == output.read_bytes()


async def test_internal_upload_route_errors(harness: Harness) -> None:
    unknown = await harness.client.put("/internal/exports/nope/output", content=b"x")
    assert (unknown.status_code, error_of(unknown)["code"]) == (404, "job_not_found")
    project_id, _ = await project_with_clip(harness)
    job = await export(harness, project_id)  # finished (failed): not running any more
    late = await harness.client.put(f"/internal/exports/{job['id']}/output", content=b"x")
    assert (late.status_code, error_of(late)["code"]) == (409, "not_running")


async def test_capabilities(harness: Harness) -> None:
    response = await harness.client.get("/capabilities")
    assert response.json() == {
        "track_kinds": ["video", "audio", "overlay"],
        "overlay_item_kinds": ["text"],
        "properties": [],
        "effects": [],
        "transitions": [],
    }
