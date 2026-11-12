"""Silences layer: FFmpeg silencedetect over the asset's audio (plan 03 §4.3)."""

import re
from pathlib import Path

from app.domain.footage import Silence, SilencesData
from app.domain.types import Ms
from app.media.analysis.base import AnalysisAsset, LayerOutcome, seconds_to_ms
from app.media.ffmpeg import run_capture

VERSION = 1
NOISE_DB = -35
MIN_SILENCE_MS = 500

_EVENT = re.compile(r"silence_(start|end):\s*(-?[0-9.]+)")


def silence_args(path: Path) -> list[str]:
    return [
        "-hide_banner",
        "-nostdin",
        "-nostats",
        "-i",
        str(path),
        "-vn",
        "-af",
        f"silencedetect=noise={NOISE_DB}dB:d={MIN_SILENCE_MS / 1000}",
        "-f",
        "null",
        "-",
    ]


def parse_silences(stderr: str, duration_ms: Ms) -> SilencesData:
    """Pair silence_start/silence_end lines. An unterminated start runs to the end."""
    items: list[Silence] = []
    start: Ms | None = None
    for kind, value in _EVENT.findall(stderr):
        at = Ms(min(max(seconds_to_ms(float(value)), 0), duration_ms))
        if kind == "start":
            start = at
        elif start is not None:
            items.append(Silence(start_ms=start, end_ms=at))
            start = None
    if start is not None:
        items.append(Silence(start_ms=start, end_ms=duration_ms))
    return SilencesData(items=[s for s in items if s.end_ms - s.start_ms >= MIN_SILENCE_MS])


async def detect_silences(ffmpeg_bin: str, asset: AnalysisAsset) -> LayerOutcome:
    if not asset.has_audio:
        return LayerOutcome.skipped("no audio")
    output = await run_capture(ffmpeg_bin, silence_args(asset.path))
    return LayerOutcome.ready(parse_silences(output.stderr, asset.duration_ms))
