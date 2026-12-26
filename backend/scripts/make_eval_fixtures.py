"""Synthetic fixtures for the footage eval (plan 03 §4.9), with exact ground truth.

Stand-ins until real recorded footage replaces them (see scripts/AGENTS.md). Two steps, because
speech comes from macOS `say` (host) and assembly needs FFmpeg (backend container):

    python3 backend/scripts/make_eval_fixtures.py speak                      # on the host
    docker compose run --rm -v "$PWD/backend:/app" backend \
        python -m scripts.make_eval_fixtures assemble                         # in the container

Outputs in data/eval/: talk.mp4, event.mp4, plain.mp4, retakes.mp4, truth.json (times in source ms),
and broll.mp4, a copy of event.mp4 that the demo chain (plan 11) and `frontend/e2e/demo.spec.ts` use
as "the B-roll". Stdlib only, so the `speak` step runs with any python3.

`assemble plain retakes` makes only the named ones and leaves the others, and their truth, alone.

long.mp4 (desktop plan 15) is an hour of speech and only made when it is named, in both steps:
`speak long`, then `assemble long`. Both can run on the host if it has FFmpeg.
"""

import array
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import wave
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

# retakes.mp4 (desktop plan 14): line, the pause after it, and whether to keep it.
RETAKES: list[tuple[str, int, bool]] = [
    ("Welcome back everyone.", 1200, True),
    ("The first tip is to keep your videos short.", 1000, False),
    ("The first tip is to keep your videos short and simple.", 1200, True),
    ("The second tip.", 700, False),
    ("The second tip is to record in a quiet room.", 1200, True),
    ("And always check your sound before you start.", 900, False),
    ("Always check your sound before you start.", 1200, True),
    ("That is all for today.", 1000, True),
]

# event.mp4: four 1280x720 shots; in shot 2 a white square falls at 12.0-12.6 s.
EVENT_SHOTS = [(0, 8000), (8000, 16000), (16000, 24000), (24000, 30000)]
EVENT_START_MS, EVENT_END_MS = 12000, 12600

# long.mp4: six topics of at least 10 minutes. Each has an opening line, and things to talk about.
LONG_TOPIC_MS = 600_000
LONG_TOPICS: list[tuple[str, list[str]]] = [
    ("choosing a microphone", ["the microphone", "a cheap recorder", "the windshield", "the cable",
     "a wireless kit", "the room", "the gain setting", "a headset"]),
    ("lighting a scene", ["the key light", "a white wall", "the window", "a cheap lamp",
     "the reflector", "the shadow", "a softbox", "the ceiling"]),
    ("holding the camera", ["the tripod", "a steady hand", "the strap", "the horizon", "the lens",
     "a slow pan", "the handle", "the frame"]),
    ("cutting an interview", ["the first question", "the long answer", "a cutaway", "the pause",
     "the best quote", "the rough cut", "the ending", "the transcript"]),
    ("finding music", ["the melody", "a drum loop", "the license", "the volume", "a quiet intro",
     "the composer", "the last chord", "the rhythm"]),
    ("publishing a video", ["the title", "the thumbnail", "a short description", "the upload",
     "the comments", "the schedule", "the first hour", "a playlist"]),
]  # fmt: skip
LONG_OPENING = "Now let's talk about {}."
LONG_PHRASE = "Okay so, here is the secret that nobody ever told me about."
LONG_PHRASE_AT_MS = 47 * 60_000
LONG_LAST = "Thank you so much for watching, and I will see you next time."
LONG_LINES = [
    "People often forget that {a} matters much more than {b}.",
    "When I started out, I spent three weeks on {a} and ignored {b} completely.",
    "If you only remember one thing, remember to check {a} before you touch {b}.",
    "My friend Laura always says that {a} can save you from {b}.",
    "You can fix {a} later, but you can never really fix {b}.",
    "Most beginners put {a} in the wrong place and then blame {b}.",
    "I tested {a} for a whole month, and the difference to {b} was tiny.",
    "There is no rule about {a}, so try {b} and see what feels right.",
    "Last summer we lost an entire day because of {a} and {b}.",
    "The simplest way to improve {a} is to write down what you want from {b}.",
    "Nobody will notice {a} unless {b} gets in the way.",
    "Take five minutes to look at {a}, and then come back to {b}.",
    "It took me years to understand how {a} and {b} work together.",
    "In a small team, one person looks after {a} and another one after {b}.",
    "Good planning means that {a} is ready long before {b}.",
]
LONG_SEED = 15
# In the last topic, a white square falls for 5 s.
LONG_EVENT = (52 * 60_000 + 10_000, 52 * 60_000 + 15_000)
RATE = 48_000


def long_lines(topic: int) -> list[str]:
    """More than the topic needs; the same ones each time."""
    name, things = LONG_TOPICS[topic]
    pairs = [(a, b) for a in things for b in things if a != b]
    choice = random.Random(LONG_SEED + topic)
    lines = [
        line.format(a=a, b=b) for line in LONG_LINES for a, b in choice.sample(pairs, len(pairs))
    ]
    return [LONG_OPENING.format(name), *choice.sample(lines, 150)]


def speak_long() -> None:
    """One WAV per line, which `assemble` can join without FFmpeg."""
    folder = SRC / "long"
    folder.mkdir(parents=True, exist_ok=True)
    for topic in range(len(LONG_TOPICS)):
        speak_lines({f"{topic}-{i:03d}": x for i, x in enumerate(long_lines(topic))}, folder)
    speak_lines({"um": "Um.", "uh": "Uh.", "phrase": LONG_PHRASE, "last": LONG_LAST}, folder)
    print(f"wrote {len(list(folder.glob('*.wav')))} lines to {folder}")


def speak_lines(lines: dict[str, str], folder: Path) -> None:
    """Speaks all lines in one go, which is much faster, and splits them at the pauses between."""
    with tempfile.TemporaryDirectory() as tmp:
        text, sound = Path(tmp) / "lines.txt", Path(tmp) / "lines.wav"
        text.write_text(" [[slnc 2000]] ".join(lines.values()))
        form = f"--data-format=LEI16@{RATE}"
        subprocess.run(["say", "-v", VOICE, form, "-o", str(sound), "-f", str(text)], check=True)
        with wave.open(str(sound)) as voice:
            data = array.array("h", voice.readframes(voice.getnframes()))
    step = RATE // 100
    loud = [max(map(abs, data[i : i + step])) > 60 for i in range(0, len(data), step)]
    spoken: list[list[int]] = []  # first and last loud step of each line
    for i, is_loud in enumerate(loud):
        if is_loud and spoken and i - spoken[-1][1] < 150:
            spoken[-1][1] = i
        elif is_loud:
            spoken.append([i, i])
    if len(spoken) != len(lines):
        sys.exit(f"expected {len(lines)} lines, heard {len(spoken)}")
    for name, (first, last) in zip(lines, spoken, strict=True):
        with wave.open(str(folder / f"{name}.wav"), "wb") as out:
            out.setparams((1, 2, RATE, 0, "NONE", ""))
            out.writeframes(data[max(first - 2, 0) * step : (last + 3) * step].tobytes())


def say(text: str, out: Path) -> None:
    subprocess.run(["say", "-v", VOICE, "-o", str(out), text], check=True)


def speak() -> None:
    SRC.mkdir(parents=True, exist_ok=True)
    for i, item in enumerate(TALK):
        if item[0] == "say":
            out = SRC / f"seg{i:02d}.aiff"
            say(item[1], out)
    for i, (line, _, _) in enumerate(RETAKES):
        say(line, SRC / f"retake{i:02d}.aiff")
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


def pause(ms: int, wav: Path) -> int:
    ffmpeg("-f", "lavfi", "-i", f"anullsrc=r=48000:cl=mono:d={ms / 1000}", str(wav))
    return ms


def spoken(name: str, wav: Path) -> int:
    ffmpeg("-i", str(SRC / f"{name}.aiff"), "-ar", "48000", "-ac", "1", str(wav))
    return duration_ms(wav)


def join_sound(parts: list[Path], length_ms: int, tmp: Path, out: Path) -> None:
    """The parts one after the other, under a plain picture."""
    listing = tmp / "parts.txt"
    listing.write_text("".join(f"file '{p}'\n" for p in parts))
    audio = tmp / "sound.wav"
    ffmpeg("-f", "concat", "-safe", "0", "-i", str(listing), "-c", "copy", str(audio))
    ffmpeg(
        "-f", "lavfi", "-i", f"color=c=0x334455:s=1280x720:r=30:d={length_ms / 1000}",
        "-i", str(audio),
        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest",
        str(out),
    )  # fmt: skip


def assemble_talk(tmp: Path) -> dict[str, object]:
    parts: list[Path] = []
    segments: list[dict[str, object]] = []
    pauses: list[list[int]] = []
    cursor = 0
    for i, item in enumerate(TALK):
        wav = tmp / f"part{i:02d}.wav"
        if item[0] == "pause":
            length = pause(int(item[1]), wav)
            if length >= 1000:
                pauses.append([cursor, cursor + length])
        else:
            length = spoken(f"seg{i:02d}", wav)
            segments.append(
                {"start_ms": cursor, "end_ms": cursor + length, "text": item[1], "kind": item[2]}
            )
        parts.append(wav)
        cursor += length
    join_sound(parts, cursor, tmp, EVAL_DIR / "talk.mp4")
    return {"duration_ms": cursor, "segments": segments, "long_pauses": pauses}


def assemble_retakes(tmp: Path) -> dict[str, object]:
    parts: list[Path] = []
    lines: list[dict[str, object]] = []
    cursor = 0
    for i, (text, after, keep) in enumerate(RETAKES):
        voice, silence = tmp / f"line{i}.wav", tmp / f"after{i}.wav"
        length = spoken(f"retake{i:02d}", voice)
        lines.append({"start_ms": cursor, "end_ms": cursor + length, "text": text, "keep": keep})
        cursor += length + pause(after, silence)
        parts += [voice, silence]
    join_sound(parts, cursor, tmp, EVAL_DIR / "retakes.mp4")
    return {"duration_ms": cursor, "lines": lines}


def assemble_long(tmp: Path) -> dict[str, object]:
    choice = random.Random(LONG_SEED)
    segments: list[dict[str, object]] = []
    pauses: list[list[int]] = []
    topics: list[dict[str, object]] = []
    sound = bytearray()

    def now() -> int:
        return len(sound) // 2 * 1000 // RATE

    def rest(ms: int) -> None:
        if ms >= 1000:
            pauses.append([now(), now() + ms])
        sound.extend(bytes(ms * RATE // 1000 * 2))

    def speak_line(file: str, text: str, kind: str) -> None:
        start = now()
        with wave.open(str(SRC / "long" / f"{file}.wav")) as voice:
            assert (voice.getframerate(), voice.getnchannels()) == (RATE, 1)
            data = voice.readframes(voice.getnframes())
        whole_ms = len(data) // 2 * 1000 // RATE * RATE // 1000 * 2  # so that times stay exact
        sound.extend(data[:whole_ms])
        segments.append({"start_ms": start, "end_ms": now(), "text": text, "kind": kind})

    phrase_said = False
    for topic, (name, _) in enumerate(LONG_TOPICS):
        start = now()
        for i, line in enumerate(long_lines(topic)):
            if now() - start >= LONG_TOPIC_MS - 5000:
                break
            speak_line(f"{topic}-{i:03d}", line, "speech")
            rest(choice.randrange(600, 1501, 20))
            if i % 13 == 6:  # 7 per topic
                um = choice.choice(["um", "uh"])
                speak_line(um, um.capitalize() + ".", "filler")
                rest(300)
            if not phrase_said and now() >= LONG_PHRASE_AT_MS:
                speak_line("phrase", LONG_PHRASE, "phrase")
                rest(800)
                phrase_said = True
        if topic == len(LONG_TOPICS) - 1:
            speak_line("last", LONG_LAST, "last")
            rest(1000)
        topics.append({"name": name, "start_ms": start, "end_ms": now()})

    wav = tmp / "long.wav"
    with wave.open(str(wav), "wb") as out:
        out.setparams((1, 2, RATE, 0, "NONE", ""))
        out.writeframes(sound)
    colors = ["0x334455", "0x553333", "0x335533", "0x555533", "0x553355", "0x335555"]
    lo, hi = (at / 1000 for at in LONG_EVENT)
    # One source per topic: painting over a single one takes ten times as long.
    pictures: list[str] = []
    for color, topic_at in zip(colors, topics, strict=True):
        seconds = (int(topic_at["end_ms"]) - int(topic_at["start_ms"])) / 1000  # type: ignore[call-overload]
        pictures += ["-f", "lavfi", "-i", f"color=c={color}:s=1280x720:r=30:d={seconds}"]
    joined = "".join(f"[{i}:v]" for i in range(len(topics)))
    fall = (
        f"{joined}concat=n={len(topics)}:v=1:a=0,"
        f"drawbox=x=620:y='max(40,min(40+(t-{lo})*120,640))':w=60:h=60:c=white:t=fill:"
        f"enable='between(t,{lo},{hi})'[picture]"
    )
    ffmpeg(
        *pictures, "-i", str(wav), "-filter_complex", fall,
        "-map", "[picture]", "-map", f"{len(topics)}:a",
        "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac",
        str(EVAL_DIR / "long.mp4"),
    )  # fmt: skip
    return {
        "duration_ms": now(),
        "segments": segments,
        "long_pauses": pauses,
        "topics": topics,
        "event": list(LONG_EVENT),
    }


def assemble_plain() -> dict[str, object]:
    ffmpeg(
        "-f", "lavfi", "-i", "smptebars=s=1280x720:r=30:d=10",
        "-f", "lavfi", "-i", "color=c=0x207020:s=1280x720:r=30:d=10",
        "-filter_complex", "[0:v][1:v]concat=n=2:v=1:a=0[v]",
        "-map", "[v]", "-c:v", "libx264", "-pix_fmt", "yuv420p",
        str(EVAL_DIR / "plain.mp4"),
    )  # fmt: skip
    return {"duration_ms": 20_000}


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


def assemble(names: list[str]) -> None:
    """The named fixtures; without names all but `long`."""
    makers = {
        "talk": lambda tmp: assemble_talk(tmp),
        "event": lambda tmp: assemble_event(),
        "plain": lambda tmp: assemble_plain(),
        "retakes": lambda tmp: assemble_retakes(tmp),
        "long": lambda tmp: assemble_long(tmp),
    }
    if unknown := set(names) - set(makers):
        sys.exit(f"unknown fixtures: {', '.join(sorted(unknown))}")
    truth_file = EVAL_DIR / "truth.json"
    truth = json.loads(truth_file.read_text()) if names else {}
    names = names or [name for name in makers if name != "long"]
    for name in names:
        with tempfile.TemporaryDirectory() as tmp:
            try:
                truth[name] = makers[name](Path(tmp))
            except subprocess.CalledProcessError:
                sys.exit(f"{name} failed; was the `speak` step run on the host?")
        if name == "event":  # the demo's B-roll (plan 11): the same footage under another name
            shutil.copyfile(EVAL_DIR / "event.mp4", EVAL_DIR / "broll.mp4")
    truth_file.write_text(json.dumps(truth, indent=1))
    print(f"wrote {', '.join(names)} and truth.json to {EVAL_DIR}")


if __name__ == "__main__":
    step = sys.argv[1] if len(sys.argv) > 1 else ""
    if step == "speak":
        speak_long() if sys.argv[2:] == ["long"] else speak()
    elif step == "assemble":
        assemble(sys.argv[2:])
    else:
        sys.exit("usage: make_eval_fixtures.py speak [long] | assemble [fixture ...]")
