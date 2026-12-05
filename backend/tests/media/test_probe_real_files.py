"""ffprobe against real generated files."""

from pathlib import Path

import pytest

from app.errors import UnsupportedMedia
from app.media.probe import probe
from tests.support.media import make_audio_only, make_clip, needs_ffmpeg

pytestmark = [pytest.mark.media, needs_ffmpeg]


@pytest.mark.parametrize(
    "kwargs, expected",
    [
        ({"size": "1280x720", "fps": 30, "audio": True}, (1280, 720, 30, True)),
        ({"size": "720x1280", "fps": 60, "audio": False}, (720, 1280, 60, False)),
        ({"size": "1280x720", "fps": 30, "audio": False, "rotate": 90}, (720, 1280, 30, False)),
    ],
    ids=["landscape with audio", "vertical silent", "rotated"],
)
async def test_probe(
    tmp_path: Path, kwargs: dict[str, object], expected: tuple[int, int, int, bool]
) -> None:
    path = make_clip(tmp_path / "clip.mp4", seconds=2, **kwargs)  # type: ignore[arg-type]
    info = await probe(path)
    assert (info.width, info.height, round(info.fps_num / info.fps_den), info.has_audio) == expected
    assert abs(info.duration_ms - 2000) <= 50


async def test_probe_accepts_audio_only(tmp_path: Path) -> None:
    # Audio-only assets are valid since plans/07-a2 §2.2; only audio tracks can use them.
    info = await probe(make_audio_only(tmp_path / "a.m4a"))
    assert (info.has_video, info.has_audio, info.width, info.height) == (False, True, 0, 0)
    assert info.duration_ms > 0


async def test_probe_rejects_garbage(tmp_path: Path) -> None:
    path = tmp_path / "x.mp4"
    path.write_bytes(b"not a video")
    with pytest.raises(UnsupportedMedia) as exc:
        await probe(path)
    assert exc.value.details["reason"] == "unreadable"
    assert exc.value.details["stderr"]
