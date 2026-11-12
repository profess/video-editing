"""Run a RenderPlan with FFmpeg, reporting progress (plan §8.2)."""

import asyncio
from collections import deque
from collections.abc import Awaitable, Callable
from pathlib import Path

from app.render.compiler import RenderPlan


class FfmpegFailed(Exception):
    def __init__(self, returncode: int, stderr_tail: list[str]):
        super().__init__(f"ffmpeg exited with {returncode}")
        self.returncode = returncode
        self.stderr_tail = stderr_tail


async def run_ffmpeg(
    plan: RenderPlan,
    text_dir: Path,
    ffmpeg_bin: str,
    on_progress: Callable[[float], Awaitable[None]] | None = None,
) -> None:
    for name, content in plan.text_files.items():
        (text_dir / name).write_text(content, encoding="utf-8")

    process = await asyncio.create_subprocess_exec(
        ffmpeg_bin,
        *plan.args,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )
    stderr_tail: deque[str] = deque(maxlen=50)

    async def read_stderr() -> None:
        assert process.stderr is not None
        async for line in process.stderr:
            stderr_tail.append(line.decode(errors="replace").rstrip())

    async def read_progress() -> None:
        assert process.stdout is not None
        total_us = max(plan.duration_ms * 1000, 1)
        async for raw in process.stdout:
            line = raw.decode(errors="replace").strip()
            if line.startswith("out_time_us=") and on_progress is not None:
                try:
                    await on_progress(int(line.split("=", 1)[1]) / total_us)
                except ValueError:
                    continue

    try:
        await asyncio.gather(read_stderr(), read_progress())
        returncode = await process.wait()
    except asyncio.CancelledError:
        process.kill()
        await process.wait()
        raise
    if returncode != 0:
        raise FfmpegFailed(returncode, list(stderr_tail))
