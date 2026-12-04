"""Measure derived media builds (plan 07-a3 §4.6): encode time, size, and FFmpeg peak memory of
the proxy and the intermediate for real uploads and a generated 4K60 clip.

In the backend container, with the plans folder mounted for the report:

    docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend \\
        python -m scripts.measure_media [files...]

With no files it measures every /data/media/*/original.* plus the generated clip.
"""

import asyncio
import datetime
import json
import os
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

from app.media.probe import probe
from app.media.transcode import (
    MediaAsset,
    intermediate_audio_args,
    intermediate_video_args,
    proxy_args,
)

DATA = Path("/data")
RESULTS_DIR = Path(__file__).resolve().parents[2] / "plans" / "results"
GENERATED = "generated 4K60 noise (60 s)"


@dataclass
class Row:
    source: str
    facts: str
    step: str
    seconds: float
    realtime: float
    size_mb: float
    maxrss_mb: float


def codec_of(path: Path) -> str:
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
         "stream=codec_name", "-of", "csv=p=0", str(path)],
        capture_output=True, text=True, check=True,
    ).stdout  # fmt: skip
    return out.strip()


def run_measured(args: list[str]) -> tuple[float, float]:
    """Run FFmpeg; return (wall seconds, its peak RSS in MB from wait4's rusage)."""
    started = time.monotonic()
    process = subprocess.Popen(["ffmpeg", *args], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    assert process.stderr is not None
    stderr = process.stderr.read().decode(errors="replace")
    _, status, usage = os.wait4(process.pid, 0)
    process.returncode = os.waitstatus_to_exitcode(status)
    seconds = time.monotonic() - started
    if process.returncode != 0:
        raise RuntimeError(stderr[-500:])
    return seconds, usage.ru_maxrss / 1024  # ru_maxrss is in KiB on Linux


def generate_4k(path: Path) -> Path:
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=s=3840x2160:r=60:d=60",
         "-vf", "noise=alls=20:allf=t+u", "-c:v", "libx264", "-crf", "23", "-preset", "veryfast",
         "-pix_fmt", "yuv420p", str(path)],
        check=True,
    )  # fmt: skip
    return path


async def measure(path: Path, label: str, work: Path) -> list[Row]:
    info = await probe(path)
    asset = MediaAsset(
        "m", path, info.width, info.height, info.fps_num, info.fps_den, info.has_audio
    )
    seconds = info.duration_ms / 1000
    facts = (
        f"{codec_of(path)} {info.width}×{info.height} "
        f"{info.fps_num / info.fps_den:.2f} fps, {seconds:.1f} s, "
        f"{path.stat().st_size / 1e6:.1f} MB"
    )
    steps = [
        ("proxy", proxy_args(path, work / "proxy.mp4", asset), work / "proxy.mp4"),
        (
            "intermediate video",
            intermediate_video_args(path, work / "inter.mp4", asset),
            work / "inter.mp4",
        ),
    ]
    if info.has_audio:
        steps.append(
            (
                "intermediate audio",
                intermediate_audio_args(path, work / "inter.wav"),
                work / "inter.wav",
            )
        )
    rows = []
    for step, args, out in steps:
        wall, rss = run_measured(args)
        rows.append(Row(label, facts, step, wall, seconds / wall, out.stat().st_size / 1e6, rss))
        print(json.dumps(rows[-1].__dict__), flush=True)
    return rows


def report(rows: list[Row]) -> Path:
    today = datetime.date.today().isoformat()
    path = RESULTS_DIR / f"07-a3-media-layers-{today}.md"
    lines = [
        f"# Derived media measurements ({today})",
        "",
        "Plan: [07-a3-media-layers.md](../07-a3-media-layers.md) §4.6. Script: "
        "`backend/scripts/measure_media.py`, in the backend container (Docker Desktop on "
        "Apple silicon, linux/arm64, Debian FFmpeg 5.1). Times are wall-clock for one FFmpeg "
        "run; × real time = source duration / encode time; memory = FFmpeg `maxrss`.",
        "",
        "| Source | Facts | Step | Encode time | × real time | Output size | Peak memory |",
        "|---|---|---|---|---|---|---|",
    ]
    for r in rows:
        lines.append(
            f"| {r.source} | {r.facts} | {r.step} | {r.seconds:.1f} s | {r.realtime:.2f}× | "
            f"{r.size_mb:.1f} MB | {r.maxrss_mb:.0f} MB |"
        )
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


async def main(files: list[str]) -> None:
    rows: list[Row] = []
    with tempfile.TemporaryDirectory(prefix="measure-") as tmp:
        work = Path(tmp)
        sources = [(Path(f), Path(f).name) for f in files] or [
            (p, f"upload {p.parent.name[:8]}") for p in sorted(DATA.glob("media/*/original.*"))
        ]
        if not files:
            sources.append((generate_4k(work / "4k60.mp4"), GENERATED))
        for path, label in sources:
            rows += await measure(path, label, work)
    print(f"report: {report(rows)}")


if __name__ == "__main__":
    asyncio.run(main(sys.argv[1:]))
