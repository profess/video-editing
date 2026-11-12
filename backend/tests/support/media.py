"""Media fixtures generated on the fly with FFmpeg's lavfi sources, and video assertions.

No video files are committed: every clip is synthesized from a solid colour (so frame
colour identifies which clip is on screen) and an optional sine tone.
"""

import json
import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path

import pytest

HAVE_FFMPEG = shutil.which("ffmpeg") is not None and shutil.which("ffprobe") is not None
needs_ffmpeg = pytest.mark.skipif(not HAVE_FFMPEG, reason="ffmpeg/ffprobe not installed")

# FFmpeg colour names follow HTML: "green" is #008000.
COLORS = {"red": (255, 0, 0), "green": (0, 128, 0), "blue": (0, 0, 255), "black": (0, 0, 0)}


def make_clip(
    path: Path,
    *,
    color: str = "red",
    size: str = "1280x720",
    seconds: float = 3,
    fps: int = 30,
    audio: bool = True,
    rotate: int | None = None,
) -> Path:
    args = [
        "ffmpeg",
        "-v",
        "error",
        "-y",
        "-f",
        "lavfi",
        "-i",
        f"color=c={color}:s={size}:r={fps}:d={seconds}",
    ]
    if audio:
        args += ["-f", "lavfi", "-i", f"sine=frequency=440:sample_rate=48000:duration={seconds}"]
    args += ["-c:v", "libx264", "-pix_fmt", "yuv420p"]
    if audio:
        args += ["-c:a", "aac", "-shortest"]
    if rotate is None:
        subprocess.run([*args, str(path)], check=True)
        return path
    # FFmpeg 5.1 only writes the rotate tag on a stream copy, so encode, then remux.
    encoded = path.with_suffix(".unrotated.mp4")
    subprocess.run([*args, str(encoded)], check=True)
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-i",
            str(encoded),
            "-c",
            "copy",
            "-metadata:s:v:0",
            f"rotate={rotate}",
            str(path),
        ],
        check=True,
    )
    encoded.unlink()
    return path


def make_audio_only(path: Path, seconds: float = 2) -> Path:
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "lavfi",
            "-i",
            f"sine=duration={seconds}",
            "-c:a",
            "aac",
            str(path),
        ],
        check=True,
    )
    return path


@dataclass
class VideoFacts:
    duration_ms: int
    width: int
    height: int
    fps: float
    video_codec: str
    audio_codec: str | None


def video_facts(path: Path) -> VideoFacts:
    out = subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-print_format",
            "json",
            "-show_streams",
            "-show_format",
            str(path),
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    data = json.loads(out)
    video = next(s for s in data["streams"] if s["codec_type"] == "video")
    audio = next((s for s in data["streams"] if s["codec_type"] == "audio"), None)
    num, den = video["avg_frame_rate"].split("/")
    return VideoFacts(
        duration_ms=round(float(data["format"]["duration"]) * 1000),
        width=int(video["width"]),
        height=int(video["height"]),
        fps=int(num) / int(den),
        video_codec=video["codec_name"],
        audio_codec=audio["codec_name"] if audio else None,
    )


def sample_rgb(path: Path, at_ms: int, crop: str | None = None) -> tuple[int, int, int]:
    """Average colour of the frame at `at_ms` (optionally of a crop=w:h:x:y region)."""
    filters = ([f"crop={crop}"] if crop else []) + ["scale=1:1"]
    raw = subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-ss",
            f"{at_ms / 1000}",
            "-i",
            str(path),
            "-frames:v",
            "1",
            "-vf",
            ",".join(filters),
            "-f",
            "rawvideo",
            "-pix_fmt",
            "rgb24",
            "-",
        ],
        check=True,
        capture_output=True,
    ).stdout
    return raw[0], raw[1], raw[2]


def assert_frame_color(
    path: Path, *, at_ms: int, color: str, crop: str | None = None, tolerance: int = 40
) -> None:
    actual = sample_rgb(path, at_ms, crop)
    expected = COLORS[color]
    where = f"frame at {at_ms} ms" + (f" (crop {crop})" if crop else "")
    assert all(abs(x - y) <= tolerance for x, y in zip(actual, expected, strict=True)), (
        f"{where} is {actual}, expected {color} {expected}"
    )


def assert_video(
    path: Path,
    *,
    duration_ms: int,
    width: int,
    height: int,
    fps: int,
    frame_ms: float | None = None,
) -> VideoFacts:
    facts = video_facts(path)
    one_frame = frame_ms if frame_ms is not None else 1000 / fps
    assert abs(facts.duration_ms - duration_ms) <= one_frame + 1, (
        f"duration {facts.duration_ms} != {duration_ms}"
    )
    assert (facts.width, facts.height) == (width, height)
    assert round(facts.fps) == fps
    assert facts.video_codec == "h264" and facts.audio_codec == "aac", facts
    return facts


def make_footage(path: Path) -> Path:
    """6 s of 'footage' with known content: red 0-2 s, blue 2-4 s, green 4-6 s (cuts at 2 s
    and 4 s), and a tone that is silent from 1.0-2.2 s and 4.0-5.0 s."""
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "lavfi",
            "-i",
            "color=c=red:s=320x240:r=30:d=2",
            "-f",
            "lavfi",
            "-i",
            "color=c=blue:s=320x240:r=30:d=2",
            "-f",
            "lavfi",
            "-i",
            "color=c=green:s=320x240:r=30:d=2",
            "-f",
            "lavfi",
            "-i",
            "aevalsrc=0.5*sin(2*PI*440*t)*(1-between(t\\,1\\,2.2))*(1-between(t\\,4\\,5))"
            ":s=48000:d=6",
            "-filter_complex",
            "[0][1][2]concat=n=3:v=1:a=0[v]",
            "-map",
            "[v]",
            "-map",
            "3:a",
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv420p",
            "-c:a",
            "aac",
            "-shortest",
            str(path),
        ],
        check=True,
    )
    return path
