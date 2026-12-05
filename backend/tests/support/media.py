"""Media fixtures generated on the fly with FFmpeg's lavfi sources, and video assertions.

No video files are committed: every clip is synthesized from a solid colour (so frame
colour identifies which clip is on screen) and an optional sine tone.
"""

import json
import math
import re
import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path

import pytest

HAVE_FFMPEG = shutil.which("ffmpeg") is not None and shutil.which("ffprobe") is not None
needs_ffmpeg = pytest.mark.skipif(not HAVE_FFMPEG, reason="ffmpeg/ffprobe not installed")

# FFmpeg colour names follow HTML: "green" is #008000.
COLORS = {"red": (255, 0, 0), "green": (0, 128, 0), "blue": (0, 0, 255), "black": (0, 0, 0)}


BT709_TAGS = ["-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709"]
BT709_TAGS += ["-color_range", "tv"]


def make_clip(
    path: Path,
    *,
    color: str = "red",
    size: str = "1280x720",
    seconds: float = 3,
    fps: int | str = 30,
    audio: bool = True,
    rotate: int | None = None,
) -> Path:
    """`fps` is an integer or an FFmpeg rational such as "30000/1001"."""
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
    # BT.709, tagged, like camera footage. Untagged HD is ambiguous: FFmpeg reads it as
    # BT.601, browsers (the compositor renderer) as BT.709 (DECISIONS 021).
    args += ["-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p"]
    args += ["-c:v", "libx264", "-pix_fmt", "yuv420p", *BT709_TAGS]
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


def make_vfr_clip(path: Path) -> Path:
    """A really variable-rate clip: 60 frames of `testsrc2`, the first 30 at 30 fps, the rest at
    15 fps (3 s), timestamps kept as they are (`setpts`, `-fps_mode passthrough`)."""
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=2",
         "-vf", "setpts='if(lt(N,30),N/30,1+(N-30)/15)/TB'", "-fps_mode", "passthrough",
         "-c:v", "libx264", "-pix_fmt", "yuv420p", str(path)],
        check=True,
    )  # fmt: skip
    return path


def make_audio_only(
    path: Path,
    seconds: float = 2,
    *,
    frequency: int = 440,
    amplitude: float = 0.125,
    stereo: bool = False,
) -> Path:
    """An audio-only file holding one sine tone (FFmpeg's `sine` default is 440 Hz at 1/8).
    Mono sources are upmixed to stereo at -3 dB per channel by every export path; `stereo`
    puts the tone at full level on both channels."""
    tone = f"{amplitude}*sin(2*PI*{frequency}*t)"
    if stereo:
        tone = f"{tone}|{tone}:c=stereo"
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "lavfi",
            "-i",
            f"aevalsrc={tone}:s=48000:d={seconds}",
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


def _color_space(path: Path) -> str:
    return subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-select_streams",
            "v:0",
            "-show_entries",
            "stream=color_space",
            "-of",
            "csv=p=0",
            str(path),
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()


def sample_rgb(path: Path, at_ms: int, crop: str | None = None) -> tuple[int, int, int]:
    """Average colour of the frame at `at_ms` (optionally of a crop=w:h:x:y region), read as a
    player reads it: FFmpeg 5.1 ignores the colour matrix tag, so a BT.709 tag is applied here."""
    matrix = ":in_color_matrix=bt709" if _color_space(path) == "bt709" else ""
    filters = ([f"crop={crop}"] if crop else []) + [f"scale=1:1{matrix}"]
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


def frame_count(path: Path) -> int:
    """Number of video frames (packets) in the file."""
    out = subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-select_streams",
            "v:0",
            "-count_packets",
            "-show_entries",
            "stream=nb_read_packets",
            "-of",
            "csv=p=0",
            str(path),
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    return int(out.strip())


def mean_volume(path: Path, start_ms: int, end_ms: int) -> float:
    """Mean volume in dB (FFmpeg `volumedetect`) of the audio between two times."""
    err = subprocess.run(
        [
            "ffmpeg",
            "-v",
            "info",
            "-nostats",
            "-ss",
            f"{start_ms / 1000}",
            "-t",
            f"{(end_ms - start_ms) / 1000}",
            "-i",
            str(path),
            "-vn",
            "-af",
            "volumedetect",
            "-f",
            "null",
            "-",
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stderr
    match = re.search(r"mean_volume: (-?[\d.]+|-inf) dB", err)
    assert match, f"volumedetect printed no mean volume:\n{err[-500:]}"
    return float(match.group(1))


def assert_mean_volume(
    path: Path, *, start_ms: int, end_ms: int, low: float = -math.inf, high: float = math.inf
) -> None:
    actual = mean_volume(path, start_ms, end_ms)
    assert low <= actual <= high, (
        f"mean volume {start_ms}-{end_ms} ms is {actual} dB, expected {low}..{high} dB"
    )


def assert_same_picture(
    actual: Path, expected: Path, *, at_ms: int, crop: str | None = None, tolerance: int = 12
) -> None:
    """The mean colour of a region matches another render within `tolerance` per channel."""
    got, want = sample_rgb(actual, at_ms, crop), sample_rgb(expected, at_ms, crop)
    where = f"frame at {at_ms} ms" + (f" (crop {crop})" if crop else "")
    assert all(abs(x - y) <= tolerance for x, y in zip(got, want, strict=True)), (
        f"{where}: {actual.name} is {got}, {expected.name} is {want} (tolerance {tolerance})"
    )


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


def make_numbered_clip(
    path: Path,
    *,
    rate: str,
    frames: int,
    vfr: bool = False,
    size: tuple[int, int] = (640, 360),
    audio: bool = True,
) -> Path:
    """Generate a clip whose top half stores each input picture's 16-bit index (plan 07-a4 §4.6):
    16 equal vertical bars, most significant bit on the left, black = 0 and white = 1; the
    bottom half is mid grey. Read it back with `read_frame_number`."""
    bars = "geq=lum='if(lt(Y,H/2),255*mod(floor(N/pow(2,15-floor(X*16/W))),2),128)':cb=128:cr=128"
    if vfr:
        bars += ",setpts='if(lt(N,30),N/30,1+(N-30)/15)/TB'"
    tone = ["-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000"] if audio else []
    audio_codec = ["-c:a", "aac", "-shortest"] if audio else []
    subprocess.run(
        [
            "ffmpeg", "-v", "error", "-y",
            "-f", "lavfi", "-i", f"color=gray:s={size[0]}x{size[1]}:r={rate}",
            *tone,
            "-vf", bars, "-frames:v", str(frames), "-fps_mode", "passthrough",
            "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", *audio_codec,
            "-movflags", "+faststart", *BT709_TAGS, str(path),
        ],
        check=True,
    )  # fmt: skip
    return path


def read_frame_number(rgb: bytes, width: int, height: int) -> int:
    """Decode a `make_numbered_clip` picture (packed RGB24): threshold 128 on the red channel at
    the centre of each of the 16 bars, a quarter of the way down."""
    y = height // 4
    number = 0
    for bit in range(16):
        x = int((bit + 0.5) * width / 16)
        number = number * 2 + int(rgb[(y * width + x) * 3] >= 128)
    return number


def decoded_frames_rgb(path: Path, indices: list[int]) -> list[bytes]:
    """Decode the pictures at the given decode-order indices as packed RGB24 (one per index)."""
    width, height = video_facts(path).width, video_facts(path).height
    selector = "+".join(f"eq(n\\,{i})" for i in indices)
    raw = subprocess.run(
        [
            "ffmpeg", "-v", "error", "-i", str(path), "-vf", f"select={selector}",
            "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "-",
        ],
        check=True,
        capture_output=True,
    ).stdout  # fmt: skip
    size = width * height * 3
    return [raw[i * size : (i + 1) * size] for i in range(len(indices))]
