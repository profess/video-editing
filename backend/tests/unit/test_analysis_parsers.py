"""Pure parts of the footage analyzers (plan 03 §4.3): FFmpeg output parsing, shot building,
transcript conversion, caption helpers. Stderr samples are real FFmpeg 5.1 output lines."""

import struct
import wave
from pathlib import Path
from types import SimpleNamespace

import pytest

from app.agent.perception import normalize_tokens
from app.domain.footage import Shot
from app.domain.types import Ms
from app.media.analysis import transcript
from app.media.analysis.captions import clean_caption, sample_times
from app.media.analysis.shots import build_shots, parse_cuts
from app.media.analysis.silences import parse_silences
from app.media.analysis.transcript import read_wav, to_transcript
from tests.support.dsl import ms, s

SILENCE_LOG = """\
size=N/A time=00:00:00.04 bitrate=N/A speed=4.27e+04x    \
[silencedetect @ 0xaaaaed2671f0] silence_start: 1
[silencedetect @ 0xaaaaed2671f0] silence_end: 2.20002 | silence_duration: 1.20002
[silencedetect @ 0xaaaaed2671f0] silence_start: 3.5
[silencedetect @ 0xaaaaed2671f0] silence_end: 3.8 | silence_duration: 0.3
[silencedetect @ 0xaaaaed2671f0] silence_start: 9.25
"""


@pytest.mark.parametrize(
    ("stderr", "duration", "expected"),
    [
        (SILENCE_LOG, s(10), [(s(1), s(2.2)), (s(9.25), s(10))]),
        ("", s(10), []),
        ("silence_start: -0.002\nsilence_end: 0.9", s(10), [(0, s(0.9))]),
    ],
    ids=["pairs, short dropped, open end runs to the end", "no silence", "negative start clamps"],
)
def test_parse_silences(stderr: str, duration: Ms, expected: list[tuple[int, int]]) -> None:
    data = parse_silences(stderr, duration)
    assert [(x.start_ms, x.end_ms) for x in data.items] == expected


def test_parse_cuts_reads_scdet_times() -> None:
    stderr = (
        "frame=    1 fps=0.0 q=-0.0 size=N/A    [scdet @ 0xaaaad57f2ec0] "
        "lavfi.scd.score: 15.625, lavfi.scd.time: 2\n"
        "[scdet @ 0xaaaad57f2ec0] lavfi.scd.score: 15.625, lavfi.scd.time: 4.0333\n"
        "[scdet @ 0xaaaad57f2ec0] lavfi.scd.score: 12.0, lavfi.scd.time: 2\n"
    )
    assert parse_cuts(stderr) == [s(2), ms(4033)]


@pytest.mark.parametrize(
    ("cuts", "duration", "expected"),
    [
        ([], s(4), [(0, s(4))]),
        ([s(2), s(4)], s(6), [(0, s(2)), (s(2), s(4)), (s(4), s(6))]),
        ([s(2), s(2.5)], s(6), [(0, s(2.5)), (s(2.5), s(6))]),
        ([s(0.5)], s(6), [(0, s(6))]),
        ([], s(25), [(0, ms(8333)), (ms(8333), ms(16667)), (ms(16667), s(25))]),
        ([s(7), s(30)], s(10), [(0, s(7)), (s(7), s(10))]),
        ([], s(0.4), [(0, s(0.4))]),
    ],
    ids=[
        "no cuts",
        "two cuts",
        "a short shot merges into the previous one",
        "a short first shot merges into the next one",
        "a long shot is split evenly into parts of at most 10 s",
        "cuts outside the asset are ignored",
        "an asset shorter than the minimum is one shot",
    ],
)
def test_build_shots(cuts: list[Ms], duration: Ms, expected: list[tuple[int, int]]) -> None:
    shots = build_shots(cuts, duration)
    assert [(x.start_ms, x.end_ms) for x in shots] == expected


def segment(start: float, end: float, text: str, words: list[tuple[float, float, str]]) -> object:
    return SimpleNamespace(
        start=start,
        end=end,
        text=text,
        words=[SimpleNamespace(start=a, end=b, word=w) for a, b, w in words],
    )


def test_to_transcript_converts_seconds_and_drops_empty_words_and_segments() -> None:
    data = to_transcript(
        [
            segment(0.0, 1.2, " Okay so,", [(0.1, 0.5, " Okay"), (0.5, 1.2, " so,")]),
            segment(1.2, 1.3, " um", [(1.25, 1.25, " um")]),
            segment(2.0, 3.0, " Hello.", [(2.0, 2.0004, " uh"), (2.1, 2.9, " Hello.")]),
        ],
        "en",
    )
    assert data.language == "en"
    assert [(x.start_ms, x.end_ms, x.text) for x in data.sentences] == [
        (s(0.1), s(1.2), "Okay so,"),
        (s(2.1), s(2.9), "Hello."),
    ]
    assert [w.text for w in data.sentences[0].words] == [" Okay", " so,"]


def test_caption_frames_are_spread_through_the_shot() -> None:
    assert sample_times(Shot(start_ms=s(10), end_ms=s(18))) == [s(11), s(13), s(15), s(17)]


@pytest.mark.parametrize(
    ("raw", "expected"),
    [
        ('  "A dog runs\n across a park."  ', "A dog runs across a park."),
        ("", None),
        (None, None),
        ("  \n ", None),
        ("x" * 400, "x" * 300),
    ],
    ids=["quotes and newlines", "empty", "none", "whitespace", "too long"],
)
def test_clean_caption(raw: str | None, expected: str | None) -> None:
    assert clean_caption(raw) == expected


def test_read_wav_returns_float_samples(tmp_path: Path) -> None:
    path = tmp_path / "a.wav"
    with wave.open(str(path), "wb") as handle:
        handle.setnchannels(1)
        handle.setsampwidth(2)
        handle.setframerate(16000)
        handle.writeframes(struct.pack("<3h", 0, 16384, -32768))
    samples = read_wav(path)
    assert samples.dtype.name == "float32"
    assert samples.tolist() == [0.0, 0.5, -1.0]


def test_whisper_is_prompted_to_keep_fillers() -> None:
    """Guards the agreed behaviour (plan 06), not Whisper itself."""
    assert transcript.VERSION == 2
    assert {"umm", "uh"} <= set(normalize_tokens(transcript.INITIAL_PROMPT))
