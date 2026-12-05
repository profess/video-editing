"""Read media facts with ffprobe. `parse_probe` is pure so it can be unit-tested."""

import asyncio
import json
import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Literal

from app.errors import UnsupportedMedia

RejectReason = Literal[
    "empty", "unreadable", "no_media_stream", "no_dimensions", "no_frame_rate", "no_duration"
]


@dataclass(frozen=True)
class ProbeResult:
    duration_ms: int
    width: int
    height: int
    fps_num: int
    fps_den: int
    has_audio: bool
    has_video: bool = True


def _rational(text: str | None) -> tuple[int, int]:
    if not text or "/" not in text:
        return (0, 0)
    num, den = text.split("/", 1)
    try:
        return (int(num), int(den))
    except ValueError:
        return (0, 0)


def _rotation(stream: dict[str, Any]) -> int:
    """Rotation in degrees from the legacy `rotate` tag or the display matrix side data."""
    tag = stream.get("tags", {}).get("rotate")
    if tag is not None:
        try:
            return int(float(tag)) % 360
        except ValueError:
            return 0
    for side in stream.get("side_data_list", []) or []:
        if "rotation" in side:
            return int(side["rotation"]) % 360
    return 0


def parse_probe(data: dict[str, Any]) -> ProbeResult:
    """Turn `ffprobe -show_streams -show_format` JSON into a ProbeResult, or raise."""
    streams = data.get("streams", [])
    video = next(
        (
            s
            for s in streams
            if s.get("codec_type") == "video"
            and not s.get("disposition", {}).get("attached_pic", 0)
        ),
        None,
    )
    has_audio = any(s.get("codec_type") == "audio" for s in streams)
    if video is None:
        if not has_audio:
            raise UnsupportedMedia(
                "file has no video or audio stream", {"reason": "no_media_stream"}
            )
        # Audio only (plans/07-a2): no picture facts; only audio tracks can use it.
        return ProbeResult(_duration_ms(data, {}), 0, 0, 0, 0, True, has_video=False)
    width, height = int(video.get("width") or 0), int(video.get("height") or 0)
    if width <= 0 or height <= 0:
        raise UnsupportedMedia("video stream has no dimensions", {"reason": "no_dimensions"})
    if _rotation(video) in (90, 270):
        width, height = height, width

    num, den = _rational(video.get("avg_frame_rate"))
    if num <= 0 or den <= 0:
        num, den = _rational(video.get("r_frame_rate"))
    if num <= 0 or den <= 0:
        raise UnsupportedMedia("could not determine the frame rate", {"reason": "no_frame_rate"})

    return ProbeResult(_duration_ms(data, video), width, height, num, den, has_audio)


def _duration_ms(data: dict[str, Any], stream: dict[str, Any]) -> int:
    duration_text = data.get("format", {}).get("duration") or stream.get("duration")
    try:
        duration_s = float(duration_text) if duration_text is not None else 0.0
    except ValueError:
        duration_s = 0.0
    duration_ms = math.floor(duration_s * 1000)
    if duration_ms <= 0:
        raise UnsupportedMedia("could not determine a positive duration", {"reason": "no_duration"})
    return duration_ms


async def probe(path: Path, ffprobe_bin: str = "ffprobe") -> ProbeResult:
    process = await asyncio.create_subprocess_exec(
        ffprobe_bin,
        "-v",
        "error",
        "-print_format",
        "json",
        "-show_streams",
        "-show_format",
        str(path),
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )
    stdout, stderr = await process.communicate()
    if process.returncode != 0:
        raise UnsupportedMedia(
            "ffprobe could not read the file",
            {"reason": "unreadable", "stderr": stderr.decode(errors="replace")[-500:]},
        )
    try:
        data = json.loads(stdout)
    except json.JSONDecodeError as exc:
        raise UnsupportedMedia("ffprobe returned invalid output", {"reason": "unreadable"}) from exc
    return parse_probe(data)
