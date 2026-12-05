"""The frame-numbered test clip (plan 07-a4 §4.6): every picture's bars read back as its index."""

from pathlib import Path

import pytest

from tests.support.media import (
    decoded_frames_rgb,
    make_numbered_clip,
    needs_ffmpeg,
    read_frame_number,
    video_facts,
)

pytestmark = [pytest.mark.media, needs_ffmpeg]

INDICES = [0, 1, 2, 255, 1000]


@pytest.mark.parametrize(
    ("rate", "vfr", "audio"),
    [("30", False, True), ("30000/1001", False, False), ("30", True, False)],
)
def test_bars_encode_the_frame_index(tmp_path: Path, rate: str, vfr: bool, audio: bool) -> None:
    clip = make_numbered_clip(
        tmp_path / "numbered.mp4", rate=rate, frames=1001, vfr=vfr, size=(320, 180), audio=audio
    )
    facts = video_facts(clip)
    assert (facts.width, facts.height) == (320, 180)
    assert (facts.audio_codec is not None) == audio
    pictures = decoded_frames_rgb(clip, INDICES)
    assert [read_frame_number(rgb, 320, 180) for rgb in pictures] == INDICES
