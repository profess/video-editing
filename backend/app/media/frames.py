"""Single video frames as JPEG: for captions (analysis) and the agent's view_frames tool."""

from collections import OrderedDict
from collections.abc import Mapping
from pathlib import Path
from typing import Protocol

from app.domain.types import AssetId, Ms
from app.media.ffmpeg import FfmpegError, run_capture
from app.storage.base import Storage

FRAME_WIDTH = 384
CACHE_SIZE = 256


class FrameUnavailable(Exception):
    """No frame could be decoded at that time (e.g. at or past the end of the file)."""


def frame_args(path: Path, source_ms: int, width: int) -> list[str]:
    """Fast seek (-ss before -i) to `source_ms`, one frame, scaled, JPEG to stdout."""
    return [
        "-hide_banner",
        "-nostdin",
        "-loglevel",
        "error",
        "-ss",
        f"{source_ms / 1000:.3f}",
        "-i",
        str(path),
        "-frames:v",
        "1",
        "-vf",
        f"scale={width}:-2",
        "-q:v",
        "5",
        "-f",
        "image2",
        "-c:v",
        "mjpeg",
        "pipe:1",
    ]


async def grab_frame(ffmpeg_bin: str, path: Path, source_ms: int, width: int) -> bytes:
    try:
        output = await run_capture(ffmpeg_bin, frame_args(path, source_ms, width))
    except FfmpegError as err:
        raise FrameUnavailable(str(err)) from err
    if not output.stdout:
        raise FrameUnavailable(f"no frame at {source_ms} ms")
    return output.stdout


class FrameSource(Protocol):
    async def frame(self, asset_id: AssetId, source_ms: Ms, width: int = FRAME_WIDTH) -> bytes:
        """A JPEG of the asset's frame at `source_ms`. Raises FrameUnavailable."""
        ...


class FfmpegFrameSource:
    """Frames from the original files through storage, with a small LRU cache per instance
    (one instance per agent run)."""

    def __init__(self, storage: Storage, keys: Mapping[AssetId, str], ffmpeg_bin: str) -> None:
        self._storage = storage
        self._keys = keys
        self._ffmpeg = ffmpeg_bin
        self._cache: OrderedDict[tuple[str, int, int], bytes] = OrderedDict()

    async def frame(self, asset_id: AssetId, source_ms: Ms, width: int = FRAME_WIDTH) -> bytes:
        key = (asset_id, source_ms, width)
        if key in self._cache:
            self._cache.move_to_end(key)
            return self._cache[key]
        storage_key = self._keys.get(asset_id)
        if storage_key is None:
            raise FrameUnavailable(f"unknown asset {asset_id}")
        try:
            async with self._storage.local_path(storage_key) as path:
                jpeg = await grab_frame(self._ffmpeg, path, source_ms, width)
        except FileNotFoundError as err:
            raise FrameUnavailable("the asset file is missing") from err
        self._cache[key] = jpeg
        if len(self._cache) > CACHE_SIZE:
            self._cache.popitem(last=False)
        return jpeg
