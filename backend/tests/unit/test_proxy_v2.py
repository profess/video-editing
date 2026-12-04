"""Proxy v2 (plans/07-a4-0): which ready layers are outdated, and the preview facts served
from a ready proxy. Pure: no DB, no FFmpeg."""

import pytest

from app.api.schemas import PreviewFacts, preview_facts
from app.db.models import AssetRow
from app.domain.media import MediaLayerName, ProxyData
from app.services.media import layer_outdated


@pytest.mark.parametrize(
    ("layer", "status", "version", "outdated"),
    [
        ("proxy", "ready", 1, True),
        ("proxy", "ready", 2, False),
        ("proxy", "failed", 1, False),
        ("proxy", "pending", 0, False),
        ("proxy", "running", 1, False),
        ("intermediate", "ready", 1, False),
    ],
    ids=[
        "ready v1 proxy",
        "ready v2 proxy",
        "failed v1 proxy",
        "pending",
        "running",
        "ready v1 intermediate is current",
    ],
)
def test_layer_outdated(layer: MediaLayerName, status: str, version: int, outdated: bool) -> None:
    assert layer_outdated(status, version, layer) is outdated


def asset_row(width: int, height: int, *, video: bool = True, audio: bool = True) -> AssetRow:
    return AssetRow(
        id="a1",
        width=width,
        height=height,
        fps_num=30000 if video else 0,
        fps_den=1001 if video else 0,
        has_video=video,
        has_audio=audio,
    )


def proxy(rate: tuple[int, int] = (30000, 1001), frames: int = 90) -> ProxyData:
    return ProxyData(
        key="media/a1/proxy.mp4",
        width=960,
        height=540,
        size_bytes=1,
        fps_num=rate[0],
        fps_den=rate[1],
        frame_count=frames,
    )


def facts(
    rate: tuple[int, int], frames: int, size: tuple[int, int], video: bool, audio: bool
) -> PreviewFacts:
    return PreviewFacts(
        rate_num=rate[0],
        rate_den=rate[1],
        frame_count=frames,
        width=size[0],
        height=size[1],
        has_video=video,
        has_audio=audio,
    )


AUDIO_ONLY_PROXY = ProxyData(key="media/a1/proxy.m4a", width=0, height=0, size_bytes=1)


@pytest.mark.parametrize(
    ("row", "proxy_data", "version", "expected"),
    [
        (asset_row(1920, 1080), None, 0, None),
        (asset_row(1920, 1080), ProxyData(key="k", width=960, height=540, size_bytes=1), 1, None),
        (
            asset_row(1281, 721),
            proxy(),
            2,
            facts((30000, 1001), 90, (1280, 720), video=True, audio=True),
        ),
        (
            asset_row(1920, 1080, audio=False),
            proxy((60, 1), 180),
            2,
            facts((60, 1), 180, (1920, 1080), video=True, audio=False),
        ),
        (
            asset_row(0, 0, video=False),
            AUDIO_ONLY_PROXY,
            2,
            facts((0, 0), 0, (0, 0), video=False, audio=True),
        ),
    ],
    ids=[
        "no ready proxy (or pending)",
        "ready v1",
        "ready v2, odd size -> intermediate size",
        "ready v2 without audio",
        "ready v2 audio-only",
    ],
)
def test_preview_facts(
    row: AssetRow, proxy_data: ProxyData | None, version: int, expected: PreviewFacts | None
) -> None:
    assert preview_facts(row, proxy_data, version) == expected
