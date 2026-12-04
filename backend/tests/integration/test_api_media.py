"""Derived media through the API (plan 07-a3 §4.4, §4.7) with real MySQL; no FFmpeg (files
are written directly to storage)."""

from typing import Any

from app.db.models import JobRow
from app.domain.media import IntermediateData, ProxyData
from app.media.transcode import VERSIONS
from app.services.media import assets_needing_media, set_media
from app.storage.local import LocalStorage
from tests.conftest import Harness
from tests.integration.helpers import create_project, error_of, insert_asset, wait_for_job
from tests.support.dsl import s


async def new_asset(h: Harness, has_audio: bool = True) -> tuple[str, str]:
    project = await create_project(h)
    return project["id"], await insert_asset(h, project["id"], s(5), has_audio=has_audio)


async def media_of(h: Harness, asset_id: str) -> dict[str, Any]:
    response = await h.client.get(f"/assets/{asset_id}")
    assert response.status_code == 200, response.text
    media: dict[str, Any] = response.json()["media"]
    return media


async def store(h: Harness, key: str, content: bytes) -> None:
    async def chunks() -> Any:
        yield content

    await LocalStorage(h.data_dir).write_stream(key, chunks(), 1 << 20)


def proxy(asset_id: str) -> ProxyData:
    return ProxyData(key=f"media/{asset_id}/proxy.mp4", width=960, height=540, size_bytes=12)


def intermediate(asset_id: str, audio: bool) -> IntermediateData:
    return IntermediateData(
        video_key=f"media/{asset_id}/intermediate.mp4",
        audio_key=f"media/{asset_id}/intermediate.wav" if audio else None,
        width=1920,
        height=1080,
        fps_num=30,
        fps_den=1,
        frame_count=150,
        size_bytes=24,
    )


async def test_an_asset_without_rows_reports_both_layers_pending(harness: Harness) -> None:
    _, asset_id = await new_asset(harness)
    assert await media_of(harness, asset_id) == {"proxy": "pending", "intermediate": "pending"}


async def test_a_ready_proxy_is_served_with_range_requests(harness: Harness) -> None:
    _, asset_id = await new_asset(harness)
    await set_media(harness.session_factory, asset_id, "proxy", "ready", data=proxy(asset_id))
    await store(harness, proxy(asset_id).key, b"0123456789AB")
    assert (await media_of(harness, asset_id))["proxy"] == "ready"
    response = await harness.client.get(f"/assets/{asset_id}/proxy", headers={"Range": "bytes=0-9"})
    assert response.status_code == 206 and response.content == b"0123456789"
    assert response.headers["content-type"] == "video/mp4"


async def test_media_file_errors(harness: Harness) -> None:
    _, asset_id = await new_asset(harness, has_audio=False)
    not_ready = await harness.client.get(f"/assets/{asset_id}/proxy")
    assert not_ready.status_code == 404 and error_of(not_ready)["code"] == "media_not_ready"

    await set_media(harness.session_factory, asset_id, "proxy", "ready", data=proxy(asset_id))
    missing_file = await harness.client.get(f"/assets/{asset_id}/proxy")
    assert error_of(missing_file)["code"] == "media_not_ready"

    await set_media(
        harness.session_factory,
        asset_id,
        "intermediate",
        "ready",
        data=intermediate(asset_id, audio=False),
    )
    no_audio = await harness.client.get(f"/assets/{asset_id}/intermediate/audio")
    assert no_audio.status_code == 404 and error_of(no_audio)["code"] == "no_audio"

    unknown = await harness.client.get("/assets/nope/proxy")
    assert unknown.status_code == 404 and error_of(unknown)["code"] == "asset_not_found"


async def test_the_intermediate_and_its_audio_are_served(harness: Harness) -> None:
    _, asset_id = await new_asset(harness)
    data = intermediate(asset_id, audio=True)
    await set_media(harness.session_factory, asset_id, "intermediate", "ready", data=data)
    await store(harness, data.video_key, b"video")
    assert data.audio_key is not None
    await store(harness, data.audio_key, b"audio")
    video = await harness.client.get(f"/assets/{asset_id}/intermediate/video")
    audio = await harness.client.get(f"/assets/{asset_id}/intermediate/audio")
    assert (video.content, audio.content) == (b"video", b"audio")
    assert audio.headers["content-type"] == "audio/wav"


async def jobs_input(h: Harness, job_id: str) -> dict[str, Any]:
    async with h.session_factory() as session:
        row = await session.get(JobRow, job_id)
        assert row is not None and row.kind == "media"
        result: dict[str, Any] = row.input
        return result


async def test_rebuild_creates_a_media_job_for_the_requested_layers(harness: Harness) -> None:
    _, asset_id = await new_asset(harness)
    for body, layers in [
        (None, ["proxy", "intermediate"]),
        ({"layers": []}, ["proxy", "intermediate"]),
        ({"layers": ["intermediate", "proxy"]}, ["proxy", "intermediate"]),
        ({"layers": ["proxy"]}, ["proxy"]),
    ]:
        response = await harness.client.post(f"/assets/{asset_id}/media", json=body)
        assert response.status_code == 202, response.text
        job_id = response.json()["job_id"]
        assert (await jobs_input(harness, job_id))["layers"] == layers
        job = await wait_for_job(harness, job_id)
        assert job["error"]["code"] == "asset_missing"  # no file behind insert_asset
    assert await media_of(harness, asset_id) == {"proxy": "failed", "intermediate": "failed"}


async def test_rebuild_is_refused_while_a_media_job_is_queued(harness: Harness) -> None:
    project_id, asset_id = await new_asset(harness)
    async with harness.session_factory() as session:
        session.add(
            JobRow(
                id="queued-media",
                project_id=project_id,
                kind="media",
                status="queued",
                input={"asset_id": asset_id, "layers": ["proxy"]},
            )
        )
        await session.commit()
    busy = await harness.client.post(f"/assets/{asset_id}/media")
    assert busy.status_code == 409 and error_of(busy)["code"] == "media_busy"


async def test_rebuild_rejects_unknown_layers(harness: Harness) -> None:
    _, asset_id = await new_asset(harness)
    response = await harness.client.post(f"/assets/{asset_id}/media", json={"layers": ["thumbs"]})
    assert response.status_code == 422


async def test_assets_needing_media_skips_finished_layers(harness: Harness) -> None:
    _, fresh = await new_asset(harness)
    _, interrupted = await new_asset(harness)
    _, done = await new_asset(harness)
    sf = harness.session_factory
    current = VERSIONS["proxy"]
    await set_media(sf, interrupted, "proxy", "ready", data=proxy(interrupted), version=current)
    await set_media(sf, interrupted, "intermediate", "running")
    await set_media(sf, done, "proxy", "ready", data=proxy(done), version=current)
    await set_media(sf, done, "intermediate", "failed", error="boom")
    async with sf() as session:
        needing = {asset.id: layers for asset, layers in await assets_needing_media(session)}
    assert needing == {fresh: ["proxy", "intermediate"], interrupted: ["intermediate"]}


def proxy_v2(asset_id: str) -> ProxyData:
    return proxy(asset_id).model_copy(update={"fps_num": 30, "fps_den": 1, "frame_count": 150})


async def test_startup_backfill_rebuilds_outdated_proxies_only(harness: Harness) -> None:
    """plans/07-a4-0 A40-c: a ready v1 proxy is queued again; a ready v2 one and the current
    intermediates are not."""
    _, old = await new_asset(harness)
    _, new = await new_asset(harness)
    sf = harness.session_factory
    for asset_id, data, version in [(old, proxy(old), 1), (new, proxy_v2(new), 2)]:
        await set_media(sf, asset_id, "proxy", "ready", data=data, version=version)
        await set_media(
            sf, asset_id, "intermediate", "ready", data=intermediate(asset_id, True), version=1
        )
    async with sf() as session:
        needing = {asset.id: layers for asset, layers in await assets_needing_media(session)}
    assert needing == {old: ["proxy"]}


async def test_preview_facts_are_served_for_v2_proxies_only(harness: Harness) -> None:
    project = await create_project(harness)
    old = await insert_asset(harness, project["id"], s(5))
    new = await insert_asset(harness, project["id"], s(5), has_audio=False)
    pending = await insert_asset(harness, project["id"], s(5))
    sf = harness.session_factory
    await set_media(sf, old, "proxy", "ready", data=proxy(old), version=1)
    await set_media(sf, new, "proxy", "ready", data=proxy_v2(new), version=2)
    response = await harness.client.get(f"/projects/{project['id']}/assets")
    assert response.status_code == 200, response.text
    facts = {asset["id"]: asset["preview_facts"] for asset in response.json()}
    assert facts == {
        old: None,
        pending: None,
        new: {
            "rate_num": 30, "rate_den": 1, "frame_count": 150, "width": 1920, "height": 1080,
            "has_video": True, "has_audio": False,
        },
    }  # fmt: skip
    single = (await harness.client.get(f"/assets/{new}")).json()
    assert single["preview_facts"] == facts[new]


async def test_rows_go_with_the_project_and_late_writes_are_ignored(harness: Harness) -> None:
    project_id, asset_id = await new_asset(harness)
    await set_media(harness.session_factory, asset_id, "proxy", "ready", data=proxy(asset_id))
    assert (await harness.client.delete(f"/projects/{project_id}")).status_code == 204
    await set_media(harness.session_factory, asset_id, "intermediate", "failed", error="late")
    async with harness.session_factory() as session:
        assert await assets_needing_media(session) == []
