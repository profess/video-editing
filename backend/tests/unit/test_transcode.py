"""Derived media argument builders (plan 07-a3 §4.2). Pure: no FFmpeg."""

from pathlib import Path

import pytest

from app.media.transcode import (
    ALIGN_AUDIO,
    MediaAsset,
    audio_proxy_args,
    gop,
    intermediate_audio_args,
    intermediate_rate,
    intermediate_size,
    intermediate_video_args,
    proxy_args,
    proxy_size,
)

SRC, DST = Path("/in/original.mov"), Path("/out/file")


def asset(
    width: int = 1920, height: int = 1080, fps: tuple[int, int] = (30, 1), audio: bool = True
) -> MediaAsset:
    return MediaAsset("a1", SRC, width, height, fps[0], fps[1], audio)


def value_after(args: list[str], flag: str) -> str:
    return args[args.index(flag) + 1]


@pytest.mark.parametrize(
    ("size", "expected"),
    [
        ((1920, 1080), (960, 540)),
        ((1080, 1920), (540, 960)),
        ((3840, 2160), (960, 540)),
        ((640, 360), (640, 360)),
        ((1280, 537), (1278, 536)),
        ((1080, 1080), (540, 540)),
    ],
    ids=["landscape", "portrait", "4k", "no upscale", "odd short side", "square"],
)
def test_proxy_size(size: tuple[int, int], expected: tuple[int, int]) -> None:
    assert proxy_size(*size) == expected


@pytest.mark.parametrize(
    ("fps", "seconds", "expected"),
    [
        ((30, 1), 0.5, 15),
        ((30, 1), 1.0, 30),
        ((30000, 1001), 1.0, 30),
        ((60, 1), 0.5, 30),
        ((24, 1), 0.5, 12),
        ((1, 1), 0.5, 1),
    ],
)
def test_gop(fps: tuple[int, int], seconds: float, expected: int) -> None:
    assert gop(*fps, seconds) == expected


def test_proxy_with_audio() -> None:
    args = proxy_args(SRC, DST, asset())
    assert value_after(args, "-vf") == "fps=30/1:start_time=0,scale=960:540,format=yuv420p"
    assert value_after(args, "-g") == "15" and value_after(args, "-keyint_min") == "15"
    assert args.count("-map") == 2 and value_after(args, "-c:a") == "aac"
    assert value_after(args, "-af") == ALIGN_AUDIO  # audio starts at source time 0, like the WAV
    assert args[-1] == str(DST) and "+faststart" in args


def test_audio_only_proxy_is_padded_to_source_time_zero() -> None:
    assert value_after(audio_proxy_args(SRC, DST), "-af") == ALIGN_AUDIO


def test_proxy_without_audio() -> None:
    args = proxy_args(SRC, DST, asset(audio=False))
    assert args.count("-map") == 1 and "-an" in args and "-c:a" not in args


def test_intermediate_video_is_cfr_without_b_frames() -> None:
    args = intermediate_video_args(SRC, DST, asset(fps=(30000, 1001)))
    assert value_after(args, "-vf").startswith("fps=30000/1001:start_time=0,")
    assert value_after(args, "-fps_mode") == "cfr"
    assert value_after(args, "-bf") == "0" and value_after(args, "-g") == "30"
    assert value_after(args, "-crf") == "12" and value_after(args, "-profile:v") == "high"
    assert "-an" in args


def test_intermediate_audio_is_16_bit_stereo_48k() -> None:
    args = intermediate_audio_args(SRC, DST)
    assert value_after(args, "-c:a") == "pcm_s16le"
    assert value_after(args, "-af") == "aresample=async=1:first_pts=0"
    assert value_after(args, "-ar") == "48000" and value_after(args, "-ac") == "2"


@pytest.mark.parametrize(
    ("fps", "expected"),
    [((30, 1), (30, 1)), ((120, 1), (120, 1)), ((240, 1), (60, 1)), ((90000, 1), (60, 1))],
)
def test_intermediate_rate_caps_absurd_rates(
    fps: tuple[int, int], expected: tuple[int, int]
) -> None:
    assert intermediate_rate(*fps) == expected


def test_a_capped_rate_drives_the_filter_and_gop() -> None:
    args = intermediate_video_args(SRC, DST, asset(fps=(90000, 1)))
    assert value_after(args, "-vf").startswith("fps=60/1:start_time=0,")
    assert value_after(args, "-g") == "60"
    assert value_after(proxy_args(SRC, DST, asset(fps=(90000, 1))), "-g") == "30"


@pytest.mark.parametrize(
    ("fps", "rate", "g"),
    [((30, 1), "30/1", "15"), ((30000, 1001), "30000/1001", "15"), ((240, 1), "60/1", "30")],
    ids=["30 fps", "29.97 fps", "240 fps capped to 60"],
)
def test_proxy_v2_follows_the_intermediate_alignment(
    fps: tuple[int, int], rate: str, g: str
) -> None:
    """plans/07-a4-0: same constant rate from source time 0, no B-frames."""
    args = proxy_args(SRC, DST, asset(fps=fps))
    assert value_after(args, "-vf") == f"fps={rate}:start_time=0,scale=960:540,format=yuv420p"
    assert value_after(args, "-fps_mode") == "cfr"
    assert value_after(args, "-bf") == "0"
    assert value_after(args, "-g") == g and value_after(args, "-profile:v") == "main"


@pytest.mark.parametrize(
    ("size", "expected"),
    [
        ((1920, 1080), (1920, 1080)),
        ((1281, 721), (1280, 720)),
        ((720, 1281), (720, 1280)),
        ((3456, 2234), (3456, 2234)),
        ((0, 0), (0, 0)),
    ],
    ids=["even", "odd", "rotated display size, odd", "screen recording", "audio-only"],
)
def test_intermediate_size_rounds_down_to_even(
    size: tuple[int, int], expected: tuple[int, int]
) -> None:
    assert intermediate_size(*size) == expected
