"""Fakes for the footage index side: frames and the transcriber (no FFmpeg, no Whisper)."""

from collections.abc import Awaitable, Callable
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from app.domain.footage import TranscriptData
from app.domain.types import AssetId, Ms
from app.media.frames import FRAME_WIDTH, FrameUnavailable
from app.render.client import RendererBusy, RenderStatus


@dataclass
class FakeFrames:
    """Returns b"<asset>@<ms>" as the 'JPEG' and records every request."""

    unavailable: set[tuple[str, int]] = field(default_factory=set)
    requests: list[tuple[str, int]] = field(default_factory=list)

    async def frame(self, asset_id: AssetId, source_ms: Ms, width: int = FRAME_WIDTH) -> bytes:
        self.requests.append((asset_id, source_ms))
        if (asset_id, source_ms) in self.unavailable:
            raise FrameUnavailable(f"no frame at {source_ms}")
        return f"{asset_id}@{source_ms}".encode()


@dataclass
class FakeTranscriber:
    """Returns `result` (empty transcript by default) or raises `error`."""

    result: TranscriptData = field(
        default_factory=lambda: TranscriptData(language="en", sentences=[])
    )
    error: Exception | None = None
    calls: list[Path] = field(default_factory=list)

    async def transcribe(self, wav: Path) -> TranscriptData:
        self.calls.append(wav)
        assert wav.exists() and wav.stat().st_size > 0, "the extracted WAV should exist"
        if self.error is not None:
            raise self.error
        return self.result


@dataclass
class FakeRenderer:
    """A scripted renderer service (plans/07-a2). `busy` answers that many starts with
    RendererBusy; `on_start` runs on a successful start (e.g. to upload an output);
    `statuses` are returned in order (the last one repeats); exceptions are raised."""

    busy: int = 0
    on_start: Callable[[dict[str, Any]], Awaitable[None]] | None = None
    statuses: list[RenderStatus | Exception] = field(
        default_factory=lambda: [RenderStatus("succeeded", 1.0)]
    )
    starts: list[dict[str, Any]] = field(default_factory=list)
    cancelled: list[str] = field(default_factory=list)

    async def start(self, payload: dict[str, Any]) -> str:
        if self.busy > 0:
            self.busy -= 1
            raise RendererBusy()
        self.starts.append(payload)
        if self.on_start is not None:
            await self.on_start(payload)
        return "r1"

    async def status(self, render_id: str) -> RenderStatus:
        step = self.statuses.pop(0) if len(self.statuses) > 1 else self.statuses[0]
        if isinstance(step, Exception):
            raise step
        return step

    async def cancel(self, render_id: str) -> None:
        self.cancelled.append(render_id)
