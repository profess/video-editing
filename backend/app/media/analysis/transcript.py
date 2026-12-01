"""Transcript layer: faster-whisper on CPU with word timings (plan 03 §4.3).

NRP has no speech-to-text endpoint, so the model runs in-process, in a worker thread. The
model is downloaded on first use into WHISPER_MODEL_DIR and loaded once per process.
"""

import asyncio
import tempfile
import threading
import wave
from collections.abc import Iterable
from pathlib import Path
from typing import Any, Protocol

from app.domain.footage import Sentence, TranscriptData, Word
from app.media.analysis.base import AnalysisAsset, LayerOutcome, seconds_to_ms
from app.media.ffmpeg import run_capture

VERSION = 2
INITIAL_PROMPT = "Umm, let me think, uh, like, hmm... okay, so, er, here's what I mean."
"""Written with disfluencies so Whisper keeps fillers instead of cleaning them up (plan 06)."""


class Transcriber(Protocol):
    async def transcribe(self, wav: Path) -> TranscriptData: ...


def audio_args(path: Path, wav: Path) -> list[str]:
    """16 kHz mono WAV, what Whisper expects."""
    return [
        "-hide_banner",
        "-nostdin",
        "-loglevel",
        "error",
        "-y",
        "-i",
        str(path),
        "-vn",
        "-ac",
        "1",
        "-ar",
        "16000",
        "-c:a",
        "pcm_s16le",
        "-f",
        "wav",
        str(wav),
    ]


def to_transcript(segments: Iterable[Any], language: str) -> TranscriptData:
    """faster-whisper segments (with .start/.end/.text/.words, seconds) -> TranscriptData.
    Words with no duration are dropped, and so are segments left without words."""
    sentences: list[Sentence] = []
    for segment in segments:
        words = [
            Word(start_ms=seconds_to_ms(w.start), end_ms=seconds_to_ms(w.end), text=w.word)
            for w in (segment.words or [])
            if seconds_to_ms(w.end) > seconds_to_ms(w.start)
        ]
        if not words:
            continue
        sentences.append(
            Sentence(
                start_ms=words[0].start_ms,
                end_ms=words[-1].end_ms,
                text=str(segment.text).strip(),
                words=words,
            )
        )
    return TranscriptData(language=language, sentences=sentences)


def read_wav(wav: Path) -> Any:
    """16-bit mono WAV -> float32 samples in [-1, 1]. Passing samples (not a path) keeps
    faster-whisper from decoding with PyAV, whose API changes between versions."""
    import numpy as np  # installed with faster-whisper

    with wave.open(str(wav), "rb") as handle:
        frames = handle.readframes(handle.getnframes())
    return np.frombuffer(frames, dtype=np.int16).astype(np.float32) / 32768.0


class WhisperTranscriber:
    def __init__(
        self, model: str, compute_type: str, cpu_threads: int, download_root: Path
    ) -> None:
        self._options = (model, compute_type, cpu_threads, str(download_root))
        self._model: Any = None
        self._lock = threading.Lock()

    def _load(self) -> Any:
        with self._lock:
            if self._model is None:
                from faster_whisper import WhisperModel  # heavy import, only when needed

                name, compute_type, threads, root = self._options
                self._model = WhisperModel(
                    name,
                    device="cpu",
                    compute_type=compute_type,
                    cpu_threads=threads,
                    download_root=root,
                )
            return self._model

    def _run(self, wav: Path) -> TranscriptData:
        segments, info = self._load().transcribe(
            read_wav(wav),
            word_timestamps=True,
            vad_filter=True,
            beam_size=5,
            initial_prompt=INITIAL_PROMPT,
        )
        return to_transcript(segments, info.language)  # consumes the lazy generator

    async def transcribe(self, wav: Path) -> TranscriptData:
        return await asyncio.to_thread(self._run, wav)


async def transcribe_asset(
    ffmpeg_bin: str, transcriber: Transcriber, asset: AnalysisAsset
) -> LayerOutcome:
    if not asset.has_audio:
        return LayerOutcome.skipped("no audio")
    with tempfile.TemporaryDirectory(prefix="transcribe-") as tmp:
        wav = Path(tmp) / "audio.wav"
        await run_capture(ffmpeg_bin, audio_args(asset.path, wav))
        return LayerOutcome.ready(await transcriber.transcribe(wav))
