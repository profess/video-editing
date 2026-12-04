"""Derived media layers with real FFmpeg (plan 07-a3 §4.7): proxy and intermediate encodings,
and upload -> media job -> files served by the API."""

import json
import subprocess
from pathlib import Path
from typing import Any

import pytest
from sqlalchemy import select

from app.api.schemas import preview_facts
from app.db.models import AssetRow, JobRow
from app.domain.document import AssetInfo
from app.domain.media import IntermediateData, ProxyData
from app.domain.types import AssetId, Ms
from app.media.probe import probe
from app.media.transcode import PROXY_VERSION, MediaAsset, build_layer
from app.render.payload import render_payload
from app.storage.local import LocalStorage
from tests.conftest import Harness
from tests.integration.helpers import create_project, wait_for_job
from tests.support.dsl import project
from tests.support.media import make_audio_only, make_clip, make_vfr_clip, needs_ffmpeg

pytestmark = [pytest.mark.media, needs_ffmpeg]


def streams(path: Path) -> list[dict[str, Any]]:
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-print_format", "json", "-show_streams", str(path)],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    result: list[dict[str, Any]] = json.loads(out)["streams"]
    return result


def keyframe_times(path: Path) -> list[float]:
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-skip_frame", "nokey",
         "-show_entries", "frame=pts_time", "-of", "csv=p=0", str(path)],
        check=True, capture_output=True, text=True,
    ).stdout  # fmt: skip
    return [float(line.strip(",")) for line in out.split()]


async def media_asset(path: Path) -> MediaAsset:
    info = await probe(path)
    return MediaAsset(
        "a1",
        path,
        info.width,
        info.height,
        info.fps_num,
        info.fps_den,
        info.has_audio,
        info.has_video,
    )


async def build(storage: LocalStorage, asset: MediaAsset, layer: str) -> Any:
    return await build_layer(
        layer,  # type: ignore[arg-type]
        asset,
        storage,
        ffmpeg_bin="ffmpeg",
        ffprobe_bin="ffprobe",
        min_free_bytes=0,
    )


async def test_proxy_is_540p_h264_with_aac_and_half_second_keyframes(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path / "store")
    asset = await media_asset(make_clip(tmp_path / "in.mp4", size="1280x720", fps=30))
    data: ProxyData = await build(storage, asset, "proxy")
    path = storage.response_path(data.key)
    video, audio = streams(path)
    assert (video["codec_name"], video["width"], video["height"]) == ("h264", 960, 540)
    assert (data.width, data.height) == (960, 540) and data.size_bytes > 0
    assert audio["codec_name"] == "aac" and audio["sample_rate"] == "48000"
    assert keyframe_times(path)[:3] == pytest.approx([0.0, 0.5, 1.0], abs=0.02)


async def test_intermediate_is_cfr_h264_high_without_b_frames_plus_a_wav(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path / "store")
    asset = await media_asset(make_clip(tmp_path / "in.mp4", size="1280x720", fps=30))
    data: IntermediateData = await build(storage, asset, "intermediate")
    (video,) = streams(storage.response_path(data.video_key))
    assert (video["codec_name"], video["profile"], video["pix_fmt"]) == ("h264", "High", "yuv420p")
    assert (video["width"], video["height"]) == (1280, 720)
    assert video["has_b_frames"] == 0 and video["r_frame_rate"] == "30/1"
    assert data.frame_count == 90 and (data.fps_num, data.fps_den) == (30, 1)
    assert data.audio_key is not None
    (wav,) = streams(storage.response_path(data.audio_key))
    assert (wav["codec_name"], wav["sample_rate"], wav["channels"]) == ("pcm_s16le", "48000", 2)


async def test_a_silent_clip_has_no_audio_anywhere(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path / "store")
    asset = await media_asset(make_clip(tmp_path / "in.mp4", audio=False))
    proxy: ProxyData = await build(storage, asset, "proxy")
    intermediate: IntermediateData = await build(storage, asset, "intermediate")
    assert [s["codec_type"] for s in streams(storage.response_path(proxy.key))] == ["video"]
    assert intermediate.audio_key is None


async def test_a_rotated_clip_is_upright_in_both_layers(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path / "store")
    asset = await media_asset(make_clip(tmp_path / "in.mp4", size="1280x720", rotate=90))
    assert (asset.width, asset.height) == (720, 1280)
    proxy: ProxyData = await build(storage, asset, "proxy")
    intermediate: IntermediateData = await build(storage, asset, "intermediate")
    assert (proxy.width, proxy.height) == (540, 960)
    assert (intermediate.width, intermediate.height) == (720, 1280)


async def test_a_variable_frame_rate_source_becomes_constant(tmp_path: Path) -> None:
    vfr = make_vfr_clip(tmp_path / "vfr.mp4")
    (source,) = streams(vfr)
    assert source["r_frame_rate"] != source["avg_frame_rate"]  # really variable
    storage = LocalStorage(tmp_path / "store")
    asset = await media_asset(vfr)
    info = await probe(vfr)
    data: IntermediateData = await build(storage, asset, "intermediate")
    (video,) = streams(storage.response_path(data.video_key))
    assert video["r_frame_rate"] == video["avg_frame_rate"] == f"{asset.fps_num}/{asset.fps_den}"
    expected = info.duration_ms / 1000 * asset.fps_num / asset.fps_den
    assert abs(data.frame_count - expected) <= 2


def mean_volume(path: Path, start: float, seconds: float) -> float:
    out = subprocess.run(
        ["ffmpeg", "-v", "info", "-ss", str(start), "-t", str(seconds), "-i", str(path),
         "-af", "volumedetect", "-f", "null", "-"],
        check=True, capture_output=True, text=True,
    ).stderr  # fmt: skip
    line = next(x for x in out.splitlines() if "mean_volume" in x)
    return float(line.split("mean_volume:")[1].split("dB")[0])


@pytest.mark.parametrize("layer", ["intermediate", "proxy"])
async def test_audio_that_starts_late_is_padded_to_source_time_zero(
    tmp_path: Path, layer: str
) -> None:
    late = tmp_path / "late.mp4"
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "color=c=red:s=320x240:r=30:d=2",
         "-itsoffset", "0.2", "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:d=1.8",
         "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", str(late)],
        check=True,
    )  # fmt: skip
    storage = LocalStorage(tmp_path / "store")
    data = await build(storage, await media_asset(late), layer)
    key = data.audio_key if layer == "intermediate" else data.key
    assert key is not None
    path = storage.response_path(key)
    assert mean_volume(path, 0.0, 0.15) < -80  # silence before the audio starts
    assert mean_volume(path, 0.3, 0.2) > -30  # the tone, where it starts in the source


async def test_no_layer_is_attempted_without_enough_free_space(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path / "store")
    asset = await media_asset(make_clip(tmp_path / "in.mp4"))
    with pytest.raises(Exception, match="not enough free disk space"):
        await build_layer(
            "proxy", asset, storage, ffmpeg_bin="ffmpeg", ffprobe_bin="ffprobe",
            min_free_bytes=storage.free_bytes() * 2,
        )  # fmt: skip
    assert not (tmp_path / "store" / "media").exists()


def first_video_pts(path: Path) -> float:
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-read_intervals", "%+#1",
         "-show_entries", "packet=pts_time", "-of", "csv=p=0", str(path)],
        check=True, capture_output=True, text=True,
    ).stdout  # fmt: skip
    return float(out.split()[0].strip(","))


def source_30(path: Path) -> Path:
    return make_clip(path, size="640x360", seconds=2, fps=30)


def source_2997(path: Path) -> Path:
    return make_clip(path, size="640x360", seconds=2, fps="30000/1001")


def source_240(path: Path) -> Path:
    return make_clip(path, size="320x240", seconds=1, fps=240)


@pytest.mark.parametrize(
    ("make", "rate"),
    [
        (source_30, (30, 1)),
        (source_2997, (30000, 1001)),
        (make_vfr_clip, None),
        (source_240, (60, 1)),
    ],
    ids=["30 fps", "29.97 fps", "variable rate", "240 fps (60 fps layers)"],
)
async def test_proxy_and_intermediate_share_rate_and_frames(
    tmp_path: Path, make: Any, rate: tuple[int, int] | None
) -> None:
    """plans/07-a4-0 P1: proxy frame i and intermediate frame i show the same source instant."""
    storage = LocalStorage(tmp_path / "store")
    asset = await media_asset(make(tmp_path / "in.mp4"))
    proxy: ProxyData = await build(storage, asset, "proxy")
    intermediate: IntermediateData = await build(storage, asset, "intermediate")
    assert (proxy.fps_num, proxy.fps_den) == (intermediate.fps_num, intermediate.fps_den)
    if rate is not None:
        assert (proxy.fps_num, proxy.fps_den) == rate
    assert proxy.frame_count == intermediate.frame_count > 0
    proxy_path = storage.response_path(proxy.key)
    assert intermediate.video_key is not None
    assert first_video_pts(proxy_path) == 0.0
    assert first_video_pts(storage.response_path(intermediate.video_key)) == 0.0
    (video, *_) = streams(proxy_path)
    assert video["has_b_frames"] == 0
    assert video["r_frame_rate"] == f"{proxy.fps_num}/{proxy.fps_den}"


@pytest.mark.parametrize("audio_only", [False, True], ids=["video with audio", "audio-only"])
async def test_preview_facts_equal_the_export_facts(tmp_path: Path, audio_only: bool) -> None:
    """plans/07-a4-0 P2: what the editor gets equals what the renderer gets."""
    path = (
        make_audio_only(tmp_path / "in.m4a")
        if audio_only
        else make_clip(tmp_path / "in.mp4", size="1280x720", seconds=2, fps="30000/1001")
    )
    asset = await media_asset(path)
    storage = LocalStorage(tmp_path / "store")
    proxy: ProxyData = await build(storage, asset, "proxy")
    intermediate: IntermediateData = await build(storage, asset, "intermediate")
    info = await probe(path)
    row = AssetRow(
        id="a1",
        width=info.width,
        height=info.height,
        fps_num=info.fps_num,
        fps_den=info.fps_den,
        has_audio=info.has_audio,
        has_video=info.has_video,
    )
    asset_info = AssetInfo(
        id=AssetId("a1"),
        duration_ms=Ms(info.duration_ms),
        width=info.width,
        height=info.height,
        fps_num=info.fps_num,
        fps_den=info.fps_den,
        has_audio=info.has_audio,
        has_video=info.has_video,
    )
    builder = project().audio_track("au") if audio_only else project()
    doc, _ = builder.clip("c1", asset=asset_info).build()
    payload = render_payload(
        doc, {AssetId("a1"): intermediate}, {AssetId("a1"): asset_info}, "http://b", "j1"
    )
    export_facts = {
        k: v for k, v in payload["assets"]["a1"].items() if k not in ("video_url", "audio_url")
    }
    facts = preview_facts(row, proxy, PROXY_VERSION)
    assert facts is not None and facts.model_dump() == export_facts


async def media_job_of(h: Harness, asset_id: str) -> str:
    async with h.session_factory() as session:
        result = await session.execute(
            select(JobRow.id).where(
                JobRow.kind == "media", JobRow.input["asset_id"].as_string() == asset_id
            )
        )
        return result.scalar_one()


@pytest.mark.integration
async def test_an_upload_gets_both_layers_and_the_api_serves_them(
    harness: Harness, tmp_path: Path
) -> None:
    project = await create_project(harness)
    clip = make_clip(tmp_path / "clip.mp4", seconds=2)
    with clip.open("rb") as handle:
        response = await harness.client.post(
            f"/projects/{project['id']}/assets", files={"file": ("clip.mp4", handle, "video/mp4")}
        )
    assert response.status_code == 201, response.text
    asset = response.json()
    assert asset["media"] == {"proxy": "pending", "intermediate": "pending"}

    job = await wait_for_job(harness, await media_job_of(harness, asset["id"]))
    assert job["status"] == "succeeded", job
    current = (await harness.client.get(f"/assets/{asset['id']}")).json()
    assert current["media"] == {"proxy": "ready", "intermediate": "ready"}, current
    assert asset["preview_facts"] is None
    assert current["preview_facts"] == {
        "rate_num": 30, "rate_den": 1, "frame_count": 60, "width": 1280, "height": 720,
        "has_video": True, "has_audio": True,
    }  # fmt: skip
    proxy = await harness.client.get(f"/assets/{asset['id']}/proxy", headers={"Range": "bytes=0-9"})
    assert proxy.status_code == 206 and len(proxy.content) == 10
    assert proxy.headers["content-type"] == "video/mp4"
    video = await harness.client.get(f"/assets/{asset['id']}/intermediate/video")
    audio = await harness.client.get(f"/assets/{asset['id']}/intermediate/audio")
    assert video.status_code == 200 and audio.status_code == 200
    assert audio.headers["content-type"] == "audio/wav"
