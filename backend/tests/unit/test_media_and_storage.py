"""ffprobe output parsing and local storage."""

from collections.abc import AsyncIterator
from pathlib import Path
from typing import Any
from unittest.mock import AsyncMock

import pytest

from app.errors import FileTooLarge, UnsupportedMedia
from app.media.probe import ProbeResult, parse_probe, probe
from app.storage.base import InvalidKey, validate_key
from app.storage.local import LocalStorage


def video(**overrides: Any) -> dict[str, Any]:
    return {
        "codec_type": "video",
        "width": 1920,
        "height": 1080,
        "avg_frame_rate": "30/1",
        **overrides,
    }


AUDIO = {"codec_type": "audio"}


@pytest.mark.parametrize(
    "data, expected",
    [
        (
            {"streams": [video(), AUDIO], "format": {"duration": "12.3456"}},
            ProbeResult(12345, 1920, 1080, 30, 1, True),
        ),
        (
            {"streams": [video(avg_frame_rate="30000/1001")], "format": {"duration": "1"}},
            ProbeResult(1000, 1920, 1080, 30000, 1001, False),
        ),
        (
            {
                "streams": [video(avg_frame_rate="0/0", r_frame_rate="25/1")],
                "format": {"duration": "2"},
            },
            ProbeResult(2000, 1920, 1080, 25, 1, False),
        ),
        (
            {"streams": [video(tags={"rotate": "90"})], "format": {"duration": "1"}},
            ProbeResult(1000, 1080, 1920, 30, 1, False),
        ),
        (
            {"streams": [video(side_data_list=[{"rotation": -90}])], "format": {"duration": "1"}},
            ProbeResult(1000, 1080, 1920, 30, 1, False),
        ),
        (
            {"streams": [video(duration="3.5")], "format": {}},
            ProbeResult(3500, 1920, 1080, 30, 1, False),
        ),
    ],
    ids=[
        "landscape with audio",
        "ntsc rate",
        "fallback rate",
        "rotate tag",
        "display matrix",
        "stream duration",
    ],
)
def test_parse_probe(data: dict[str, Any], expected: ProbeResult) -> None:
    assert parse_probe(data) == expected


@pytest.mark.parametrize(
    "data, message, reason",
    [
        (
            {"streams": [], "format": {"duration": "1"}},
            "no video or audio stream",
            "no_media_stream",
        ),
        (
            {"streams": [video(disposition={"attached_pic": 1})], "format": {"duration": "1"}},
            "no video or audio stream",
            "no_media_stream",
        ),
        ({"streams": [AUDIO], "format": {"duration": "0"}}, "positive duration", "no_duration"),
        ({"streams": [video()], "format": {"duration": "0"}}, "positive duration", "no_duration"),
        (
            {"streams": [video(avg_frame_rate="0/0")], "format": {"duration": "1"}},
            "frame rate",
            "no_frame_rate",
        ),
        ({"streams": [video(width=0)]}, "no dimensions", "no_dimensions"),
    ],
    ids=[
        "no streams",
        "cover art only",
        "silent audio length",
        "zero duration",
        "no rate",
        "no dimensions",
    ],
)
def test_parse_probe_rejects(data: dict[str, Any], message: str, reason: str) -> None:
    with pytest.raises(UnsupportedMedia, match=message) as exc:
        parse_probe(data)
    assert exc.value.details["reason"] == reason


@pytest.mark.parametrize(
    "streams",
    [[AUDIO], [video(disposition={"attached_pic": 1}), AUDIO]],
    ids=["audio only", "audio with cover art"],
)
def test_parse_probe_accepts_audio_only(streams: list[dict[str, Any]]) -> None:
    result = parse_probe({"streams": streams, "format": {"duration": "2.5"}})
    assert (result.has_video, result.has_audio, result.duration_ms) == (False, True, 2500)
    assert (result.width, result.height, result.fps_num, result.fps_den) == (0, 0, 0, 0)


@pytest.mark.parametrize("key", ["media/a/original.mp4", "exports/x.mp4", "tmp/abc"])
def test_valid_keys(key: str) -> None:
    assert validate_key(key) == key


@pytest.mark.parametrize("key", ["", "/etc/passwd", "media/../x", "a//b", "a/./b", "a\\b"])
def test_invalid_keys(key: str) -> None:
    with pytest.raises(InvalidKey):
        validate_key(key)


async def chunks(*parts: bytes) -> AsyncIterator[bytes]:
    for part in parts:
        yield part


async def test_local_storage_write_move_delete(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path)
    assert await storage.write_stream("tmp/x", chunks(b"ab", b"cd"), max_bytes=10) == 4
    await storage.move("tmp/x", "media/a/original.mp4")
    async with storage.local_path("media/a/original.mp4") as path:
        assert path.read_bytes() == b"abcd"
    await storage.delete_prefix("media/a")
    assert not await storage.exists("media/a/original.mp4")


async def test_local_storage_rejects_oversized_writes_and_leaves_nothing(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path)
    with pytest.raises(FileTooLarge):
        await storage.write_stream("tmp/x", chunks(b"abc", b"def"), max_bytes=4)
    assert not await storage.exists("tmp/x")


async def test_new_local_file_is_removed_on_error(tmp_path: Path) -> None:
    storage = LocalStorage(tmp_path)
    with pytest.raises(RuntimeError):
        async with storage.new_local_file("exports/x.mp4") as path:
            path.write_bytes(b"partial")
            raise RuntimeError
    assert not await storage.exists("exports/x.mp4")


async def test_probe_reports_invalid_output(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path
) -> None:
    process = AsyncMock()
    process.returncode = 0
    process.communicate.return_value = (b"invalid JSON", b"")
    monkeypatch.setattr("asyncio.create_subprocess_exec", AsyncMock(return_value=process))
    with pytest.raises(UnsupportedMedia, match="invalid output") as exc:
        await probe(tmp_path / "clip.mp4")
    assert exc.value.details == {"reason": "unreadable"}
