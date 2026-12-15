"""Synthetic fixtures for the footage eval (plan 03 §4.9), with exact ground truth.

Stand-ins until real recorded footage replaces them (see scripts/AGENTS.md). Two steps, because
speech comes from macOS `say` (host) and assembly needs FFmpeg (backend container):

    python3 backend/scripts/make_eval_fixtures.py speak                      # on the host
    docker compose run --rm -v "$PWD/backend:/app" backend \
        python -m scripts.make_eval_fixtures assemble                         # in the container

Outputs in data/eval/: talk.mp4, event.mp4, truth.json (times in source ms), and broll.mp4, a
copy of event.mp4 that the demo chain (plan 11) and `frontend/e2e/demo.spec.ts` use as "the
B-roll". Stdlib only, so the `speak` step runs with any python3.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

EVAL_DIR = Path(os.environ.get("DATA_DIR", Path(__file__).resolve().parents[2] / "data")) / "eval"
SRC = EVAL_DIR / "src"
VOICE = "Samantha"

# talk.mp4: ("say", text, kind) or ("pause", ms). Kinds: speech, filler, phrase (starts with
# "Okay so"). Long pauses (>= 1 s) are the ones "cut the silences" must remove.
TALK: list[tuple[str, ...]] = [
    ("say", "Hi everyone, welcome back to the channel.", "speech"),
    ("pause", "1500"),
    ("say", "Um.", "filler"),
    ("pause", "300"),
    ("say", "Today we're going to look at three quick editing tricks.", "speech"),
    ("pause", "1200"),
    ("say", "The first one is cutting out the pauses.", "speech"),
    ("pause", "400"),
    ("say", "Uh.", "filler"),
    ("pause", "300"),
    ("say", "It makes every video feel faster.", "speech"),
    ("pause", "1400"),
    ("say", "Okay so, the second trick is to start with your best line.", "phrase"),
    ("pause", "400"),
    ("say", "Um.", "filler"),
    ("pause", "300"),
    ("say", "People decide in the first few seconds whether to keep watching.", "speech"),
    ("pause", "1100"),
    ("say", "And the last one is adding captions, because most people watch on mute.", "speech"),
    ("pause", "1000"),
]

# event.mp4: four 1280x720 shots; in shot 2 a white square falls at 12.0-12.6 s.
EVENT_SHOTS = [(0, 8000), (8000, 16000), (16000, 24000), (24000, 30000)]
EVENT_START_MS, EVENT_END_MS = 12000, 12600


def speak() -> None:
    SRC.mkdir(parents=True, exist_ok=True)
    for i, item in enumerate(TALK):
        if item[0] == "say":
            out = SRC / f"seg{i:02d}.aiff"
            subprocess.run(["say", "-v", VOICE, "-o", str(out), item[1]], check=True)
    print(f"wrote {len(list(SRC.glob('*.aiff')))} speech segments to {SRC}")


def ffmpeg(*args: str) -> None:
    subprocess.run(["ffmpeg", "-v", "error", "-y", *args], check=True)


def duration_ms(path: Path) -> int:
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", str(path)],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    return round(float(out) * 1000)


def assemble_talk(tmp: Path) -> dict[str, object]:
    parts: list[Path] = []
    segments: list[dict[str, object]] = []
    pauses: list[list[int]] = []
    cursor = 0
    for i, item in enumerate(TALK):
        wav = tmp / f"part{i:02d}.wav"
        if item[0] == "pause":
            length = int(item[1])
            ffmpeg("-f", "lavfi", "-i", f"anullsrc=r=48000:cl=mono:d={length / 1000}", str(wav))
            if length >= 1000:
                pauses.append([cursor, cursor + length])
        else:
            ffmpeg("-i", str(SRC / f"seg{i:02d}.aiff"), "-ar", "48000", "-ac", "1", str(wav))
            length = duration_ms(wav)
            segments.append(
                {"start_ms": cursor, "end_ms": cursor + length, "text": item[1], "kind": item[2]}
            )
        parts.append(wav)
        cursor += length
    listing = tmp / "parts.txt"
    listing.write_text("".join(f"file '{p}'\n" for p in parts))
    audio = tmp / "talk.wav"
    ffmpeg("-f", "concat", "-safe", "0", "-i", str(listing), "-c", "copy", str(audio))
    seconds = cursor / 1000
    ffmpeg(
        "-f", "lavfi", "-i", f"color=c=0x334455:s=1280x720:r=30:d={seconds}",
        "-i", str(audio),
        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest",
        str(EVAL_DIR / "talk.mp4"),
    )  # fmt: skip
    return {"duration_ms": cursor, "segments": segments, "long_pauses": pauses}


def assemble_event() -> dict[str, object]:
    fall = "drawbox=x=620:y='if(lt(t,4),40,min(40+(t-4)*1000,600))':w=40:h=40:color=white:t=fill"
    ffmpeg(
        "-f", "lavfi", "-i", "testsrc2=s=1280x720:r=30:d=8",
        "-f", "lavfi", "-i", "color=c=0x101060:s=1280x720:r=30:d=8",
        "-f", "lavfi", "-i", "smptebars=s=1280x720:r=30:d=8",
        "-f", "lavfi", "-i", "color=c=0x207020:s=1280x720:r=30:d=6",
        "-filter_complex",
        f"[1:v]{fall}[fall];[3:v]drawbox=x=440:y=260:w=400:h=200:color=black:t=fill[end];"
        "[0:v][fall][2:v][end]concat=n=4:v=1:a=0[v]",
        "-map", "[v]", "-c:v", "libx264", "-pix_fmt", "yuv420p",
        str(EVAL_DIR / "event.mp4"),
    )  # fmt: skip
    return {
        "duration_ms": EVENT_SHOTS[-1][1],
        "shots": [list(s) for s in EVENT_SHOTS],
        "event_shot": 1,
        "event": [EVENT_START_MS, EVENT_END_MS],
        "event_description": "a white square falls from the top to the bottom",
    }


def assemble() -> None:
    missing = [i for i, item in enumerate(TALK) if item[0] == "say"]
    if not all((SRC / f"seg{i:02d}.aiff").exists() for i in missing):
        sys.exit(f"speech segments missing in {SRC}: run the `speak` step on the host first")
    with tempfile.TemporaryDirectory() as tmp:
        truth = {"talk": assemble_talk(Path(tmp)), "event": assemble_event()}
    (EVAL_DIR / "truth.json").write_text(json.dumps(truth, indent=1))
    # The demo's B-roll (plan 11): the same footage under a name the agent can match.
    shutil.copyfile(EVAL_DIR / "event.mp4", EVAL_DIR / "broll.mp4")
    print(f"wrote talk.mp4, event.mp4, broll.mp4 and truth.json to {EVAL_DIR}")


if __name__ == "__main__":
    step = sys.argv[1] if len(sys.argv) > 1 else ""
    if step == "speak":
        speak()
    elif step == "assemble":
        assemble()
    else:
        sys.exit("usage: make_eval_fixtures.py speak|assemble")
