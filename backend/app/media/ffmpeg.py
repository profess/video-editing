"""Run FFmpeg and capture its output: shared by the analyzers and frame grabs."""

import asyncio
from dataclasses import dataclass


class FfmpegError(Exception):
    """FFmpeg exited with an error. The message holds the tail of its stderr (no paths kept)."""


@dataclass(frozen=True)
class FfmpegOutput:
    stdout: bytes
    stderr: str


async def run_capture(ffmpeg_bin: str, args: list[str]) -> FfmpegOutput:
    """Run `ffmpeg <args>` and return stdout/stderr; raise FfmpegError on a non-zero exit."""
    process = await asyncio.create_subprocess_exec(
        ffmpeg_bin,
        *args,
        stdin=asyncio.subprocess.DEVNULL,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
    )
    stdout, stderr = await process.communicate()
    text = stderr.decode(errors="replace")
    if process.returncode != 0:
        tail = text.strip().splitlines()[-1:] or ["no output"]
        raise FfmpegError(f"ffmpeg exited with {process.returncode}: {tail[0][-300:]}")
    return FfmpegOutput(stdout, text)
