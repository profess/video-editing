"""Derived media (plan 07-a3 §4.2): pure FFmpeg argument builders for the proxy and the
intermediate, and `build_layer`, which runs them through storage.

- **proxy**: shorter side at most 540 px, 0.5 s GOP, AAC; for the editor preview. Since v2
  (plans/07-a4-0) it follows the intermediate's alignment contract (same constant rate from
  source time 0, no B-frames), so proxy frame i and intermediate frame i show the same instant;
  its audio, like the WAV, is padded to start at source time 0.
- **intermediate**: source resolution, constant frame rate at the probed rate, H.264 CRF 12,
  no B-frames, 1 s GOP, video only, plus a 16-bit PCM WAV sidecar; for exports (phase 0, G8).
"""

import asyncio
from dataclasses import dataclass
from pathlib import Path

from app.domain.media import IntermediateData, MediaLayerName, ProxyData
from app.media.ffmpeg import FfmpegError, run_capture
from app.media.probe import probe
from app.storage.base import Storage

PROXY_VERSION = 2
INTERMEDIATE_VERSION = 1
VERSIONS: dict[MediaLayerName, int] = {"proxy": PROXY_VERSION, "intermediate": INTERMEDIATE_VERSION}
PROXY_SHORT_SIDE = 540
MAX_INTERMEDIATE_FPS = 120
"""Above this (absurd or slow-motion rates), the intermediate is 60 fps (plan 07-a3 A3-h)."""
ALIGN_AUDIO = "aresample=async=1:first_pts=0"
"""Audio sample 0 is source time 0: a late start is padded with silence. Used by the WAV
intermediate and (since proxy v2, plans/07-a4-0) by the proxy's AAC, so both line up."""


class NotEnoughSpace(Exception):
    """Free disk space is below the configured minimum; the layer is not attempted."""


@dataclass(frozen=True)
class MediaAsset:
    asset_id: str
    path: Path
    """Local path of the original."""
    width: int
    height: int
    fps_num: int
    fps_den: int
    has_audio: bool
    has_video: bool = True
    """False for audio-only assets: the proxy is an M4A and the intermediate only a WAV."""


def proxy_key(asset_id: str, has_video: bool = True) -> str:
    return f"media/{asset_id}/proxy.{'mp4' if has_video else 'm4a'}"


def intermediate_video_key(asset_id: str) -> str:
    return f"media/{asset_id}/intermediate.mp4"


def intermediate_audio_key(asset_id: str) -> str:
    return f"media/{asset_id}/intermediate.wav"


def proxy_size(width: int, height: int) -> tuple[int, int]:
    """Shorter side min(540, source) rounded down to even; longer side scaled to match, even."""
    short, long = min(width, height), max(width, height)
    s = max(2, min(PROXY_SHORT_SIDE, short) // 2 * 2)
    scaled = max(2, round(long * s / short / 2) * 2)
    return (scaled, s) if width >= height else (s, scaled)


def intermediate_size(width: int, height: int) -> tuple[int, int]:
    """The intermediate's picture size: the display size rounded down to even (its
    `scale=trunc(iw/2)*2:trunc(ih/2)*2`)."""
    return (width // 2 * 2, height // 2 * 2)


def gop(fps_num: int, fps_den: int, seconds: float) -> int:
    """Frames in `seconds` at fps_num/fps_den, at least 1."""
    return max(1, round(fps_num * seconds / fps_den))


def intermediate_rate(fps_num: int, fps_den: int) -> tuple[int, int]:
    """The intermediate's constant frame rate: the source rate, or 60 above 120 fps."""
    return (60, 1) if fps_num > MAX_INTERMEDIATE_FPS * fps_den else (fps_num, fps_den)


def audio_proxy_args(src: Path, dst: Path) -> list[str]:
    """Audio-only assets (plans/07-a2): an AAC M4A the editor can play."""
    return [
        "-nostdin", "-v", "error", "-y", "-i", str(src),
        "-map", "0:a:0", "-vn", "-af", ALIGN_AUDIO,
        "-c:a", "aac", "-b:a", "128k", "-ac", "2", "-ar", "48000",
        "-movflags", "+faststart", str(dst),
    ]  # fmt: skip


def proxy_args(src: Path, dst: Path, asset: MediaAsset) -> list[str]:
    width, height = proxy_size(asset.width, asset.height)
    num, den = intermediate_rate(asset.fps_num, asset.fps_den)
    g = str(gop(num, den, 0.5))
    audio = (
        ["-af", ALIGN_AUDIO, "-c:a", "aac", "-b:a", "128k", "-ac", "2", "-ar", "48000"]
        if asset.has_audio
        else ["-an"]
    )
    return [
        "-nostdin", "-v", "error", "-y", "-i", str(src),
        "-map", "0:v:0", *(["-map", "0:a:0"] if asset.has_audio else []),
        # The intermediate's alignment (plans/07-a4-0): same rate from source time 0, no B-frames
        "-vf", f"fps={num}/{den}:start_time=0,scale={width}:{height},format=yuv420p",
        "-fps_mode", "cfr",
        "-c:v", "libx264", "-preset", "veryfast", "-crf", "23", "-profile:v", "main",
        "-g", g, "-keyint_min", g, "-sc_threshold", "0", "-bf", "0",
        *audio,
        "-movflags", "+faststart", str(dst),
    ]  # fmt: skip


def intermediate_video_args(src: Path, dst: Path, asset: MediaAsset) -> list[str]:
    num, den = intermediate_rate(asset.fps_num, asset.fps_den)
    g = str(gop(num, den, 1.0))
    return [
        "-nostdin", "-v", "error", "-y", "-i", str(src),
        "-map", "0:v:0", "-an",
        # start_time=0: frame i is source time i/rate, from the container start (alignment)
        "-vf", f"fps={num}/{den}:start_time=0,"
        "scale=trunc(iw/2)*2:trunc(ih/2)*2,format=yuv420p",
        "-fps_mode", "cfr",
        "-c:v", "libx264", "-preset", "medium", "-crf", "12", "-profile:v", "high",
        "-pix_fmt", "yuv420p", "-g", g, "-keyint_min", g, "-sc_threshold", "0", "-bf", "0",
        "-movflags", "+faststart", str(dst),
    ]  # fmt: skip


def intermediate_audio_args(src: Path, dst: Path) -> list[str]:
    return [
        "-nostdin", "-v", "error", "-y", "-i", str(src),
        "-map", "0:a:0", "-vn", "-af", ALIGN_AUDIO,
        "-ac", "2", "-ar", "48000", "-c:a", "pcm_s16le", str(dst),
    ]  # fmt: skip


async def count_frames(path: Path, ffprobe_bin: str) -> int:
    process = await asyncio.create_subprocess_exec(
        ffprobe_bin, "-v", "error", "-select_streams", "v:0", "-count_packets",
        "-show_entries", "stream=nb_read_packets", "-of", "csv=p=0", str(path),
        stdin=asyncio.subprocess.DEVNULL,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )  # fmt: skip
    stdout, _ = await process.communicate()
    text = stdout.decode().strip().rstrip(",")
    if process.returncode != 0 or not text.isdigit():
        raise FfmpegError("ffprobe could not count the video frames")
    return int(text)


async def build_layer(
    layer: MediaLayerName,
    asset: MediaAsset,
    storage: Storage,
    *,
    ffmpeg_bin: str,
    ffprobe_bin: str,
    min_free_bytes: int,
) -> ProxyData | IntermediateData:
    """Make one layer and store it. Nothing is stored when it fails."""
    if storage.free_bytes() < min_free_bytes:
        raise NotEnoughSpace("not enough free disk space")
    if layer == "proxy":
        key = proxy_key(asset.asset_id, asset.has_video)
        async with storage.new_local_file(key) as dst:
            if not asset.has_video:
                await run_capture(ffmpeg_bin, audio_proxy_args(asset.path, dst))
                return ProxyData(key=key, width=0, height=0, size_bytes=dst.stat().st_size)
            await run_capture(ffmpeg_bin, proxy_args(asset.path, dst, asset))
            info = await probe(dst, ffprobe_bin)
            frames = await count_frames(dst, ffprobe_bin)
            size = dst.stat().st_size
        num, den = intermediate_rate(asset.fps_num, asset.fps_den)
        return ProxyData(
            key=key,
            width=info.width,
            height=info.height,
            size_bytes=size,
            fps_num=num,
            fps_den=den,
            frame_count=frames,
        )

    if not asset.has_video:
        wav_key = intermediate_audio_key(asset.asset_id)
        async with storage.new_local_file(wav_key) as wav:
            await run_capture(ffmpeg_bin, intermediate_audio_args(asset.path, wav))
            size = wav.stat().st_size
        return IntermediateData(
            video_key=None,
            audio_key=wav_key,
            width=0,
            height=0,
            fps_num=0,
            fps_den=0,
            frame_count=0,
            size_bytes=size,
        )

    video_key = intermediate_video_key(asset.asset_id)
    audio_key = intermediate_audio_key(asset.asset_id) if asset.has_audio else None
    async with storage.new_local_file(video_key) as dst:
        await run_capture(ffmpeg_bin, intermediate_video_args(asset.path, dst, asset))
        info = await probe(dst, ffprobe_bin)
        frames = await count_frames(dst, ffprobe_bin)
        size = dst.stat().st_size
    if audio_key is not None:
        try:
            async with storage.new_local_file(audio_key) as wav:
                await run_capture(ffmpeg_bin, intermediate_audio_args(asset.path, wav))
                size += wav.stat().st_size
        except BaseException:
            await storage.delete(video_key)
            raise
    num, den = intermediate_rate(asset.fps_num, asset.fps_den)
    return IntermediateData(
        video_key=video_key,
        audio_key=audio_key,
        width=info.width,
        height=info.height,
        fps_num=num,
        fps_den=den,
        frame_count=frames,
        size_bytes=size,
    )
