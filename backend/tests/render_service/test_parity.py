"""Parity of the compositor renderer with the FFmpeg compiler (plans/07-a2 §4.4, acceptance R1).

Needs the running renderer service, MySQL and FFmpeg, so it runs in the backend container:

    docker compose up -d renderer && docker compose run --rm backend pytest -m renderer

The app is served by a real uvicorn server in the test's event loop, because the renderer
fetches the intermediates from it and uploads the export to it over HTTP. Each case uploads
generated clips, waits for their media jobs, edits, exports through the renderer, and checks
the MP4; cases 1, 2 and 5 also export the same document with FFmpeg and compare the two.
"""

import asyncio
import os
import socket
from collections.abc import AsyncIterator
from dataclasses import dataclass
from pathlib import Path
from typing import Literal

import httpx
import pytest
import uvicorn

from app.agent.llm import FakeLLMClient, LLMResponse
from app.config import Settings
from app.main import create_app
from tests.integration.helpers import create_project, edit, op, wait_for_job
from tests.support.fakes import FakeTranscriber
from tests.support.media import (
    assert_frame_color,
    assert_mean_volume,
    assert_same_picture,
    assert_video,
    frame_count,
    make_audio_only,
    make_clip,
    needs_ffmpeg,
    sample_rgb,
)

RENDERER_URL = os.environ.get("RENDERER_URL", "http://renderer:8300")

pytestmark = [pytest.mark.renderer, pytest.mark.integration, pytest.mark.media, needs_ffmpeg]

Exporter = Literal["compositor", "ffmpeg"]


@pytest.fixture(scope="session")
def renderer_url() -> str:
    try:
        healthy = httpx.get(f"{RENDERER_URL}/health", timeout=2).status_code == 200
    except httpx.HTTPError:
        healthy = False
    if not healthy:
        pytest.skip(f"no renderer answers at {RENDERER_URL}/health (docker compose up renderer)")
    return RENDERER_URL


@dataclass
class Live:
    """The app behind a real HTTP server the renderer can reach."""

    client: httpx.AsyncClient
    settings: Settings

    async def upload(self, project_id: str, path: Path) -> str:
        """Upload a file and wait for its media job (the intermediate the renderer reads)."""
        with path.open("rb") as handle:
            response = await self.client.post(
                f"/projects/{project_id}/assets", files={"file": (path.name, handle)}
            )
        assert response.status_code == 201, response.text
        asset_id: str = response.json()["id"]
        jobs = (await self.client.get(f"/projects/{project_id}/jobs")).json()
        for job in jobs:  # this upload's media job, and any earlier one (all must succeed)
            if job["kind"] == "media":
                done = await wait_for_job(self, job["id"], timeout_s=120)
                assert done["status"] == "succeeded", done
        return asset_id

    async def export(
        self, project_id: str, version: int, out: Path, exporter: Exporter = "compositor"
    ) -> Path:
        self.settings.export_renderer = exporter
        response = await self.client.post(
            f"/projects/{project_id}/exports", json={"base_version": version}
        )
        assert response.status_code == 202, response.text
        job = await wait_for_job(self, response.json()["job_id"], timeout_s=300)
        assert job["status"] == "succeeded", job
        download = await self.client.get(f"/jobs/{job['id']}/output")
        assert download.status_code == 200
        out.write_bytes(download.content)
        return out


@pytest.fixture
async def live(database_url: str, renderer_url: str, tmp_path: Path) -> AsyncIterator[Live]:
    settings = Settings(
        database_url=database_url,
        data_dir=tmp_path / "data",
        llm_agent_vision=False,
        media_min_free_bytes=0,
        export_renderer="compositor",
        renderer_url=renderer_url,
        render_poll_interval_s=0.2,
    )
    app = create_app(
        settings,
        llm=FakeLLMClient([]),
        vision_llm=FakeLLMClient([], fallback=LLMResponse(content="a test shot")),
        transcriber=FakeTranscriber(),
    )
    server = uvicorn.Server(uvicorn.Config(app, host="0.0.0.0", port=0, log_level="warning"))
    serving = asyncio.create_task(server.serve())
    while not server.started:
        assert not serving.done(), "uvicorn stopped while starting"
        await asyncio.sleep(0.01)
    port = server.servers[0].sockets[0].getsockname()[1]
    settings.backend_internal_url = f"http://{socket.gethostbyname(socket.gethostname())}:{port}"
    async with httpx.AsyncClient(base_url=f"http://127.0.0.1:{port}", timeout=60) as client:
        yield Live(client, settings)
    server.should_exit = True
    await serving


# Chromium converts BT.709 video to RGB with libyuv, whose blue coefficient is clamped
# (2.0 instead of 2.112): fully saturated blue comes out up to 12.5 levels darker. 16 leaves
# room for that plus encoder rounding (DECISIONS 022).
COLOUR_TOLERANCE = 16


def assert_same_render(
    compositor: Path, ffmpeg: Path, *, duration_ms: int, crops: list[str | None]
) -> None:
    """Equal frame counts, and the same mean colour at every sampled time inside the video."""
    assert frame_count(compositor) == frame_count(ffmpeg)
    for at_ms in (500, 2000, 3500, 5000):
        if at_ms < duration_ms:
            for crop in crops:
                assert_same_picture(
                    compositor, ffmpeg, at_ms=at_ms, crop=crop, tolerance=COLOUR_TOLERANCE
                )


async def test_edit_sequence_matches_the_ffmpeg_export(live: Live, tmp_path: Path) -> None:
    """Case 1: the edit sequence of `test_edit_and_export_end_to_end`, same asserts."""
    pid = (await create_project(live))["id"]
    red = await live.upload(pid, make_clip(tmp_path / "red.mp4", color="red", seconds=3))
    blue = await live.upload(
        pid, make_clip(tmp_path / "blue.mp4", color="blue", size="720x1280", seconds=3)
    )
    green = await live.upload(
        pid, make_clip(tmp_path / "green.mp4", color="green", audio=False, seconds=3)
    )
    body = (
        await edit(
            live,
            pid,
            1,
            op("add_clip", asset_id=red),
            op("add_clip", asset_id=blue),
            op("add_clip", asset_id=green),
        )
    ).json()
    red_id, blue_id, green_id = (r["created_ids"][0] for r in body["results"])
    body = (await edit(live, pid, 2, op("split_clip", clip_id=red_id, at_ms=1000))).json()
    red_tail = body["results"][0]["created_ids"][0]
    body = (
        await edit(
            live,
            pid,
            3,
            op("delete_clip", clip_id=red_tail, ripple=True),  # red 0-1, blue 1-4, green 4-7
            op("move_clip", clip_id=green_id, timeline_start_ms=0, make_room=True),
            op("trim_clip", clip_id=blue_id, source_out_ms=2000, ripple=True),
            op(
                "add_text",
                text="Intro",
                timeline_start_ms=0,
                duration_ms=1500,
                style={"position": "center", "font_size": 200},
            ),
        )
    ).json()
    assert body["version"] == 4, body  # green 0-3, red 3-4, blue 4-6, "Intro" 0-1.5

    out = await live.export(pid, 4, tmp_path / "compositor.mp4")
    assert_video(out, duration_ms=6000, width=1920, height=1080, fps=60)
    assert_frame_color(out, at_ms=2000, color="green")
    assert_frame_color(out, at_ms=3500, color="red")
    assert_frame_color(out, at_ms=5000, color="blue", crop="200:200:860:440")
    assert_frame_color(out, at_ms=5000, color="black", crop="100:100:20:490")  # pillarbox
    text_crop = "600:150:660:465"
    with_text, without_text = (
        sum(sample_rgb(out, 500, text_crop)),
        sum(sample_rgb(out, 2500, text_crop)),
    )
    assert with_text > without_text + 30, (with_text, without_text)

    reference = await live.export(pid, 4, tmp_path / "ffmpeg.mp4", exporter="ffmpeg")
    assert_same_render(
        out,
        reference,
        duration_ms=6000,
        crops=[None, "200:200:860:440", "100:100:20:490", text_crop],
    )


async def test_text_past_the_end_at_120_fps_matches_the_ffmpeg_export(
    live: Live, tmp_path: Path
) -> None:
    """Case 2: `test_export_pads_text_past_the_end_and_supports_high_fps`, same asserts."""
    pid = (await create_project(live, fps=120, width=1280, height=720))["id"]
    clip = await live.upload(pid, make_clip(tmp_path / "r.mp4", color="red", seconds=1, fps=30))
    await edit(
        live,
        pid,
        1,
        op("add_clip", asset_id=clip),
        op("add_text", text="The end", timeline_start_ms=500, duration_ms=1000),
    )
    out = await live.export(pid, 2, tmp_path / "compositor.mp4")
    assert_video(out, duration_ms=1500, width=1280, height=720, fps=120)
    assert_frame_color(out, at_ms=1400, color="black", crop="100:100:0:0")

    reference = await live.export(pid, 2, tmp_path / "ffmpeg.mp4", exporter="ffmpeg")
    assert_same_render(out, reference, duration_ms=1500, crops=[None, "100:100:0:0"])


async def test_an_upper_video_track_is_layered_over_the_main_track(
    live: Live, tmp_path: Path
) -> None:
    """Case 3: a portrait clip on an upper track; its pillarbox shows the track below."""
    pid = (await create_project(live))["id"]
    blue = await live.upload(
        pid, make_clip(tmp_path / "blue.mp4", color="blue", size="1920x1080", seconds=3)
    )
    green = await live.upload(
        pid, make_clip(tmp_path / "green.mp4", color="green", size="720x1280", seconds=2)
    )
    body = (await edit(live, pid, 1, op("add_track", kind="video"))).json()
    upper = body["results"][0]["created_ids"][0]
    await edit(
        live,
        pid,
        2,
        op("add_clip", asset_id=blue),
        op("add_clip", asset_id=green, track_id=upper, timeline_start_ms=1000),
    )
    out = await live.export(pid, 3, tmp_path / "compositor.mp4")
    assert_video(out, duration_ms=3000, width=1920, height=1080, fps=60)
    assert_frame_color(out, at_ms=500, color="blue", crop="200:200:860:440")
    assert_frame_color(out, at_ms=2000, color="green", crop="200:200:860:440")
    assert_frame_color(out, at_ms=2000, color="blue", crop="100:100:100:490")


async def test_an_audio_track_is_mixed_in(live: Live, tmp_path: Path) -> None:
    """Case 4: a −12 dBFS-peak 1 kHz stereo tone on an audio track at 1-3 s over a silent clip.
    (Stereo, because a mono source is upmixed at −3 dB per channel, by both exporters.)"""
    pid = (await create_project(live))["id"]
    red = await live.upload(
        pid, make_clip(tmp_path / "red.mp4", color="red", audio=False, seconds=3)
    )
    tone = await live.upload(
        pid,
        make_audio_only(
            tmp_path / "tone.m4a", seconds=3, frequency=1000, amplitude=0.25, stereo=True
        ),
    )
    body = (await edit(live, pid, 1, op("add_track", kind="audio"))).json()
    audio = body["results"][0]["created_ids"][0]
    await edit(
        live,
        pid,
        2,
        op("add_clip", asset_id=red),
        op(
            "add_clip",
            asset_id=tone,
            track_id=audio,
            timeline_start_ms=1000,
            source_out_ms=2000,
        ),
    )
    out = await live.export(pid, 3, tmp_path / "compositor.mp4")
    assert_video(out, duration_ms=3000, width=1920, height=1080, fps=60)
    assert_mean_volume(out, start_ms=0, end_ms=900, high=-60)
    assert_mean_volume(out, start_ms=1100, end_ms=2900, low=-18, high=-13)


async def test_text_with_a_background_matches_the_ffmpeg_export(live: Live, tmp_path: Path) -> None:
    """Case 5: white "Hello" at the bottom, with a background box, over a black clip."""
    pid = (await create_project(live))["id"]
    black = await live.upload(pid, make_clip(tmp_path / "black.mp4", color="black", seconds=3))
    await edit(
        live,
        pid,
        1,
        op("add_clip", asset_id=black),
        op(
            "add_text",
            text="Hello",
            timeline_start_ms=0,
            duration_ms=3000,
            style={"position": "bottom", "font_size": 120, "background": True},
        ),
    )
    out = await live.export(pid, 2, tmp_path / "compositor.mp4")
    width, height = 1920, 1080
    text_crop = f"{width // 3}:150:{width // 3}:{round(height * 0.92) - 150}"
    assert all(channel > 16 for channel in sample_rgb(out, 1000, text_crop)), sample_rgb(
        out, 1000, text_crop
    )
    assert_frame_color(out, at_ms=1000, color="black", crop="100:100:0:0")

    reference = await live.export(pid, 2, tmp_path / "ffmpeg.mp4", exporter="ffmpeg")
    assert_same_render(out, reference, duration_ms=3000, crops=[text_crop, "100:100:0:0"])
