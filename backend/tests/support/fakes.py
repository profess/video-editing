"""Fakes for the footage index side: frames and the transcriber (no FFmpeg, no Whisper)."""

from dataclasses import dataclass, field
from pathlib import Path

from app.domain.footage import TranscriptData
from app.domain.types import AssetId, Ms
from app.media.frames import FRAME_WIDTH, FrameUnavailable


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
