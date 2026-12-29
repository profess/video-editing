"""Compares the app's beats with the known beats of real songs (plan 10 §4.2).

In data/eval/beats/ (private, never in git): `<name>.mp3`, and `<name>.txt` with one beat in ms per
line. From the repo root, after building editor-cli:

    uv run --project evals python -m evals.compare_beats

A song passes if at least 90 % of the app's beats are within 50 ms of a known one, and at least
45 % of the known ones are found: every second beat is enough. A beat halfway between two known
ones is wrong: a cut there is half a beat late.
"""

import asyncio
import bisect
import itertools
import sys
from pathlib import Path

from evals.desktop_agent import build_layers
from evals.support.settings import get_settings

NEAR_MS = 50


def share(times: list[float], targets: list[float]) -> float:
    """How many of `times` are close to one of the sorted `targets`."""

    def near(time: float) -> bool:
        i = bisect.bisect(targets, time)
        return any(abs(target - time) <= NEAR_MS for target in targets[max(i - 1, 0) : i + 1])

    return sum(map(near, times)) / max(len(times), 1)


async def compare(song: Path) -> bool:
    known = [float(line) for line in song.with_suffix(".txt").read_text().split()]
    beats = (await build_layers(song, without={"captions", "transcript"}))["beats"]
    found = [beat["at_ms"] for beat in beats["beats"] if beat["at_ms"] <= known[-1] + NEAR_MS]
    between = [(a + b) / 2 for a, b in itertools.pairwise(known)]
    on, off, of_known = share(found, known), share(found, between), share(known, found)
    passed = on >= 0.9 and of_known >= 0.45
    print(
        f"[{'pass' if passed else 'FAIL'}] {song.stem}: {beats['bpm']} BPM, {len(found)} beats: "
        f"{on:.0%} on the beat, {off:.0%} off-beat, {1 - on - off:.0%} elsewhere; "
        f"{of_known:.0%} of the {len(known)} known ones found"
    )
    return passed


async def main() -> None:
    songs = sorted((get_settings().eval_dir / "beats").glob("*.mp3"))
    results = await asyncio.gather(*(compare(song) for song in songs))
    sys.exit(0 if results and all(results) else 1)


if __name__ == "__main__":
    asyncio.run(main())
