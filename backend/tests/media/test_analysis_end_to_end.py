"""Footage index end to end (plan 03 §4.11): upload -> analyze job with real FFmpeg and MySQL,
a fake transcriber and a fake vision model."""

from pathlib import Path
from typing import Any

import pytest

from app.agent.llm import LLMError
from app.domain.footage import Sentence, TranscriptData, Word
from app.domain.types import AssetId, Ms
from app.media.frames import FfmpegFrameSource
from app.services.projects import get_asset
from app.storage.local import LocalStorage
from tests.conftest import Harness
from tests.integration.helpers import create_project, error_of
from tests.support.dsl import s
from tests.support.media import make_clip, make_footage, needs_ffmpeg

pytestmark = [pytest.mark.media, pytest.mark.integration, needs_ffmpeg]

FRAME_MS = 34  # one frame at 30 fps, rounded up


async def upload(h: Harness, project_id: str, path: Path) -> dict[str, Any]:
    with path.open("rb") as handle:
        response = await h.client.post(
            f"/projects/{project_id}/assets", files={"file": (path.name, handle, "video/mp4")}
        )
    assert response.status_code == 201, response.text
    asset: dict[str, Any] = response.json()
    return asset


async def index_of(h: Harness, asset_id: str) -> dict[str, Any]:
    response = await h.client.get(f"/assets/{asset_id}/index")
    assert response.status_code == 200, response.text
    layers: dict[str, Any] = response.json()["layers"]
    return layers


async def statuses(h: Harness, asset_id: str) -> dict[str, str]:
    analysis: dict[str, str] = (await h.client.get(f"/assets/{asset_id}")).json()["analysis"]
    return analysis


async def analyze_jobs(h: Harness, project_id: str) -> list[dict[str, Any]]:
    jobs = (await h.client.get(f"/projects/{project_id}/jobs")).json()
    return [j for j in jobs if j["kind"] == "analyze"]


def assert_spans(actual: list[dict[str, int]], expected: list[tuple[int, int]], tol: int) -> None:
    pairs = [(x["start_ms"], x["end_ms"]) for x in actual]
    assert len(pairs) == len(expected), f"{pairs} vs {expected}"
    for (a0, a1), (e0, e1) in zip(pairs, expected, strict=True):
        assert abs(a0 - e0) <= tol and abs(a1 - e1) <= tol, f"{pairs} vs {expected} (±{tol} ms)"


async def test_upload_builds_every_layer_of_the_index(harness: Harness, tmp_path: Path) -> None:
    harness.transcriber.result = TranscriptData(
        language="en",
        sentences=[
            Sentence(
                start_ms=Ms(100),
                end_ms=Ms(900),
                text="Hello there",
                words=[
                    Word(start_ms=Ms(100), end_ms=Ms(500), text=" Hello"),
                    Word(start_ms=Ms(500), end_ms=Ms(900), text=" there"),
                ],
            )
        ],
    )
    project = await create_project(harness)
    asset = await upload(harness, project["id"], make_footage(tmp_path / "footage.mp4"))
    assert asset["analysis"] == dict.fromkeys(
        ["silences", "transcript", "shots", "captions"], "pending"
    )

    assert await statuses(harness, asset["id"]) == dict.fromkeys(
        ["silences", "transcript", "shots", "captions"], "ready"
    )
    layers = await index_of(harness, asset["id"])
    assert_spans(layers["silences"]["data"]["items"], [(s(1), s(2.2)), (s(4), s(5))], tol=50)
    assert_spans(
        layers["shots"]["data"]["items"], [(0, s(2)), (s(2), s(4)), (s(4), s(6))], FRAME_MS
    )
    assert layers["captions"]["data"]["captions"] == ["a test shot"] * 3
    assert layers["transcript"]["data"]["sentences"][0]["text"] == "Hello there"
    assert len(harness.transcriber.calls) == 1

    # The vision model saw 4 frames per shot, as images.
    first = harness.vision_llm.requests[0][0]["content"]
    assert [p["type"] for p in first] == ["text"] + ["image_url"] * 4

    jobs = await analyze_jobs(harness, project["id"])
    assert [(j["status"], j["result"]["layers"]["captions"]) for j in jobs] == [
        ("succeeded", "ready")
    ]


async def test_audio_layers_are_skipped_without_audio(harness: Harness, tmp_path: Path) -> None:
    project = await create_project(harness)
    asset = await upload(harness, project["id"], make_clip(tmp_path / "v.mp4", audio=False))
    assert await statuses(harness, asset["id"]) == {
        "silences": "skipped",
        "transcript": "skipped",
        "shots": "ready",
        "captions": "ready",
    }
    assert (await index_of(harness, asset["id"]))["transcript"]["error"] == "no audio"
    assert harness.transcriber.calls == []


async def test_a_failing_layer_fails_alone_and_can_be_retried(
    harness: Harness, tmp_path: Path
) -> None:
    harness.transcriber.error = RuntimeError("model crashed")
    project = await create_project(harness)
    asset = await upload(harness, project["id"], make_footage(tmp_path / "f.mp4"))

    assert await statuses(harness, asset["id"]) == {
        "silences": "ready",
        "transcript": "failed",
        "shots": "ready",
        "captions": "ready",
    }
    assert (await index_of(harness, asset["id"]))["transcript"]["error"] == (
        "RuntimeError: model crashed"
    )
    [job] = await analyze_jobs(harness, project["id"])
    assert job["status"] == "failed" and job["error"]["code"] == "analysis_failed"
    assert job["error"]["details"]["layers"]["transcript"] == "failed"

    harness.transcriber.error = None
    captions_before = len(harness.vision_llm.requests)
    retry = await harness.client.post(f"/assets/{asset['id']}/analyze")
    assert retry.status_code == 202, retry.text
    assert (await statuses(harness, asset["id"]))["transcript"] == "ready"
    assert len(harness.vision_llm.requests) == captions_before  # only the failed layer re-ran

    nothing = await harness.client.post(f"/assets/{asset['id']}/analyze")
    assert (nothing.status_code, error_of(nothing)["code"]) == (422, "nothing_to_analyze")
    forced = await harness.client.post(f"/assets/{asset['id']}/analyze", json={"force": True})
    assert forced.status_code == 202


async def test_captions_fail_when_no_shot_can_be_captioned(
    harness: Harness, tmp_path: Path
) -> None:
    harness.vision_llm.fallback = LLMError("vision model unavailable")
    project = await create_project(harness)
    asset = await upload(harness, project["id"], make_footage(tmp_path / "f.mp4"))
    layers = await index_of(harness, asset["id"])
    assert layers["captions"]["status"] == "failed"
    assert layers["captions"]["error"].startswith("no shot could be captioned")
    assert layers["shots"]["status"] == "ready"


async def test_frame_source_grabs_jpegs_from_the_original(harness: Harness, tmp_path: Path) -> None:
    project = await create_project(harness)
    asset = await upload(harness, project["id"], make_footage(tmp_path / "f.mp4"))
    async with harness.session_factory() as session:
        key = (await get_asset(session, asset["id"])).original_key
    frames = FfmpegFrameSource(
        LocalStorage(harness.data_dir), {AssetId(asset["id"]): key}, "ffmpeg"
    )
    jpeg = await frames.frame(AssetId(asset["id"]), Ms(3000))
    assert jpeg[:2] == b"\xff\xd8" and len(jpeg) > 100
    assert await frames.frame(AssetId(asset["id"]), Ms(3000)) is jpeg  # cached
