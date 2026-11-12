"""Shots layer: FFmpeg scdet cuts, then shots of 1-10 s covering the asset (plan 03 §4.3)."""

import itertools
import math
import re
from pathlib import Path

from app.domain.footage import Shot, ShotsData
from app.domain.types import Ms
from app.media.analysis.base import AnalysisAsset, LayerOutcome, seconds_to_ms
from app.media.ffmpeg import run_capture

VERSION = 1
SCENE_THRESHOLD = 10
MAX_SHOT_MS = 10_000
MIN_SHOT_MS = 1_000

_CUT = re.compile(r"lavfi\.scd\.time:\s*([0-9.]+)")


def scene_args(path: Path) -> list[str]:
    return [
        "-hide_banner",
        "-nostdin",
        "-nostats",
        "-i",
        str(path),
        "-an",
        "-vf",
        f"scale=320:-2,scdet=threshold={SCENE_THRESHOLD}",
        "-f",
        "null",
        "-",
    ]


def parse_cuts(stderr: str) -> list[Ms]:
    return sorted({seconds_to_ms(float(value)) for value in _CUT.findall(stderr)})


def build_shots(
    cuts: list[Ms],
    duration_ms: Ms,
    max_ms: int = MAX_SHOT_MS,
    min_ms: int = MIN_SHOT_MS,
) -> list[Shot]:
    """Contiguous shots over [0, duration): merge shots shorter than `min_ms` into the
    previous one (the next one if first), then split shots longer than `max_ms` evenly."""
    bounds = [0, *sorted({c for c in cuts if 0 < c < duration_ms}), duration_ms]
    merged: list[list[int]] = []
    for start, end in itertools.pairwise(bounds):
        if merged and end - start < min_ms:
            merged[-1][1] = end
        else:
            merged.append([start, end])
    if len(merged) > 1 and merged[0][1] - merged[0][0] < min_ms:
        merged[1][0] = merged[0][0]
        merged.pop(0)
    shots: list[Shot] = []
    for start, end in merged:
        parts = max(1, math.ceil((end - start) / max_ms))
        edges = [start + round(i * (end - start) / parts) for i in range(parts + 1)]
        shots += [Shot(start_ms=Ms(a), end_ms=Ms(b)) for a, b in itertools.pairwise(edges)]
    return shots


async def detect_shots(ffmpeg_bin: str, asset: AnalysisAsset) -> LayerOutcome:
    output = await run_capture(ffmpeg_bin, scene_args(asset.path))
    return LayerOutcome.ready(
        ShotsData(items=build_shots(parse_cuts(output.stderr), asset.duration_ms))
    )
