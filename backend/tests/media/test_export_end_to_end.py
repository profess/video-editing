"""Upload -> edit -> export through the API with real FFmpeg and MySQL (acceptance A2/A3)."""

from pathlib import Path
from typing import Any

import pytest
from sqlalchemy import select

from app.db.models import JobRow
from tests.conftest import Harness
from tests.integration.helpers import create_project, edit, error_of, op, wait_for_job
from tests.support.media import (
    assert_frame_color,
    assert_video,
    make_audio_only,
    make_clip,
    needs_ffmpeg,
)

pytestmark = [pytest.mark.media, pytest.mark.integration, needs_ffmpeg]


async def upload(h: Harness, project_id: str, path: Path) -> dict[str, Any]:
    with path.open("rb") as handle:
        response = await h.client.post(
            f"/projects/{project_id}/assets", files={"file": (path.name, handle, "video/mp4")}
        )
    assert response.status_code == 201, response.text
    asset: dict[str, Any] = response.json()
    return asset


async def export(h: Harness, project_id: str, version: int, out: Path) -> Path:
    response = await h.client.post(
        f"/projects/{project_id}/exports", json={"base_version": version}
    )
    assert response.status_code == 202, response.text
    job = (await h.client.get(f"/jobs/{response.json()['job_id']}")).json()
    assert job["status"] == "succeeded", job
    download = await h.client.get(f"/jobs/{job['id']}/output")
    assert download.status_code == 200
    out.write_bytes(download.content)
    return out


async def test_upload_rejects_files_without_media(harness: Harness, tmp_path: Path) -> None:
    project = await create_project(harness)
    text = tmp_path / "notes.txt"
    text.write_text("not a video")
    with text.open("rb") as handle:
        response = await harness.client.post(
            f"/projects/{project['id']}/assets", files={"file": ("notes.txt", handle, "text/plain")}
        )
    assert (response.status_code, error_of(response)["code"]) == (415, "unsupported_media")
    assert not any((harness.data_dir / "tmp").glob("*"))


async def test_upload_accepts_audio_only(harness: Harness, tmp_path: Path) -> None:
    """Audio-only uploads (plans/07-a2 §2.2): an M4A proxy, a WAV-only intermediate, and no
    shots or captions."""
    project = await create_project(harness)
    with make_audio_only(tmp_path / "a.m4a").open("rb") as handle:
        response = await harness.client.post(
            f"/projects/{project['id']}/assets", files={"file": ("a.m4a", handle, "audio/mp4")}
        )
    assert response.status_code == 201, response.text
    asset = response.json()
    assert (asset["has_video"], asset["has_audio"], asset["width"]) == (False, True, 0)
    async with harness.session_factory() as session:
        jobs = (await session.execute(select(JobRow).where(JobRow.kind == "media"))).scalars()
        media_job = next(iter(jobs)).id
    assert (await wait_for_job(harness, media_job))["status"] == "succeeded"
    current = (await harness.client.get(f"/assets/{asset['id']}")).json()
    assert current["analysis"]["shots"] == "skipped"
    assert current["analysis"]["captions"] == "skipped"
    proxy = await harness.client.get(f"/assets/{asset['id']}/proxy")
    assert proxy.status_code == 200 and proxy.headers["content-type"] == "audio/mp4"
    video = await harness.client.get(f"/assets/{asset['id']}/intermediate/video")
    assert error_of(video)["code"] == "no_video"
    audio = await harness.client.get(f"/assets/{asset['id']}/intermediate/audio")
    assert audio.status_code == 200


async def test_upload_records_probe_facts_and_serves_ranges(
    harness: Harness, tmp_path: Path
) -> None:
    project = await create_project(harness)
    asset = await upload(
        harness, project["id"], make_clip(tmp_path / "v.mp4", size="720x1280", audio=False)
    )
    assert (asset["width"], asset["height"], asset["has_audio"]) == (720, 1280, False)
    ranged = await harness.client.get(f"/assets/{asset['id']}/file", headers={"Range": "bytes=0-9"})
    assert ranged.status_code == 206 and len(ranged.content) == 10


async def test_edit_and_export_end_to_end(harness: Harness, tmp_path: Path) -> None:
    project = await create_project(harness)
    pid = project["id"]
    red = await upload(harness, pid, make_clip(tmp_path / "red.mp4", color="red", seconds=3))
    blue = await upload(
        harness, pid, make_clip(tmp_path / "blue.mp4", color="blue", size="720x1280", seconds=3)
    )
    green = await upload(
        harness, pid, make_clip(tmp_path / "green.mp4", color="green", audio=False, seconds=3)
    )

    body = (
        await edit(
            harness,
            pid,
            1,
            op("add_clip", asset_id=red["id"]),
            op("add_clip", asset_id=blue["id"]),
            op("add_clip", asset_id=green["id"]),
        )
    ).json()
    red_id, blue_id, green_id = (r["created_ids"][0] for r in body["results"])
    # timeline: red 0-3, blue 3-6, green 6-9

    body = (await edit(harness, pid, 2, op("split_clip", clip_id=red_id, at_ms=1000))).json()
    red_tail = body["results"][0]["created_ids"][0]
    body = (
        await edit(
            harness,
            pid,
            3,
            op("delete_clip", clip_id=red_tail, ripple=True),  # red 0-1, blue 1-4, green 4-7
            op(
                "move_clip", clip_id=green_id, timeline_start_ms=0, make_room=True
            ),  # green 0-3, red 3-4, blue 4-7
            op("trim_clip", clip_id=blue_id, source_out_ms=2000, ripple=True),  # blue 4-6
            op(
                "add_text",
                text="Intro",
                timeline_start_ms=0,
                duration_ms=1500,
                style={"position": "center", "font_size": 200},
            ),
        )
    ).json()
    assert body["version"] == 4, body

    undone = (await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 4})).json()
    redone = (
        await harness.client.post(f"/projects/{pid}/redo", json={"base_version": undone["version"]})
    ).json()
    assert redone["document"] == body["document"]

    out = await export(harness, pid, redone["version"], tmp_path / "out.mp4")
    assert_video(out, duration_ms=6000, width=1920, height=1080, fps=60)
    assert_frame_color(out, at_ms=2000, color="green")
    assert_frame_color(out, at_ms=3500, color="red")
    assert_frame_color(out, at_ms=5000, color="blue", crop="200:200:860:440")
    assert_frame_color(out, at_ms=5000, color="black", crop="100:100:20:490")  # pillarbox
    # Text: the centre of the frame is lighter while "Intro" is on screen than after it.
    with_text = _brightness(out, 500, "600:150:660:465")
    without_text = _brightness(out, 2500, "600:150:660:465")
    assert with_text > without_text + 30, (with_text, without_text)


def _brightness(path: Path, at_ms: int, crop: str) -> int:
    from tests.support.media import sample_rgb

    return sum(sample_rgb(path, at_ms, crop))


async def test_export_pads_text_past_the_end_and_supports_high_fps(
    harness: Harness, tmp_path: Path
) -> None:
    project = await create_project(harness, fps=120, width=1280, height=720)
    pid = project["id"]
    clip = await upload(harness, pid, make_clip(tmp_path / "r.mp4", color="red", seconds=1, fps=30))
    await edit(
        harness,
        pid,
        1,
        op("add_clip", asset_id=clip["id"]),
        op("add_text", text="The end", timeline_start_ms=500, duration_ms=1000),
    )
    out = await export(harness, pid, 2, tmp_path / "out.mp4")
    assert_video(out, duration_ms=1500, width=1280, height=720, fps=120)
    assert_frame_color(out, at_ms=1400, color="black", crop="100:100:0:0")
