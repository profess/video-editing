"""Prepare the deterministic video preview fixtures in the shared data volume."""

import sys
from pathlib import Path

from tests.support.media import make_audio_only, make_clip, make_numbered_clip


def main(directory: Path) -> None:
    directory.mkdir(parents=True, exist_ok=True)
    for name, rate, frames, vfr in (
        ("numbered-30", "30", 180, False),
        ("numbered-2997", "30000/1001", 180, False),
        ("numbered-vfr", "30", 180, True),
        ("numbered-60", "60", 240, False),
    ):
        path = directory / f"{name}.mp4"
        if not path.exists():
            make_numbered_clip(path, rate=rate, frames=frames, vfr=vfr)
    if not (directory / "preview-blue.mp4").exists():
        make_clip(directory / "preview-blue.mp4", color="blue", size="320x360", audio=False)
    if not (directory / "preview-music.m4a").exists():
        make_audio_only(directory / "preview-music.m4a", 5)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
