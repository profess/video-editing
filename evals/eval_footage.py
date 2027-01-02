"""Footage evaluation: the agent edits generated footage, using the index and frames.

Indexes the fixtures with the app's analyzers (cached in data/eval/<name>.desktop-index.json;
delete a file to index again), runs the app's agent, and checks the resulting document against
data/eval/truth.json. Pass bar: each case succeeds in at least 4 of 5 runs. Never run in CI.

F1 to F7: edits of one file; F7 proposes an edit and then revises it. L1 and L2 choose footage
from the library, B1 follows a brief, R1 and R2 check the review round (plan 14 §4.8).
`--cases L1,R1` runs only some.

`--demo` runs only the demo chain instead: C1 (Plan mode) cleanup, C2 B-roll over the phrase, C3
title, each on the previous step's result, at 1920x1080@60 with vision off. Bar: at least
ceil(0.8 x N) full chains.

G1 to G6 (plan 15 §4.9) edit an hour of footage, if `long.mp4` was made. H1 to H7 (plan 10 §5)
make or change an edit to music, if `action` was made.

From the repo root, after building editor-cli (preset `debug`) and making the fixtures
(make_eval_fixtures.py):

    uv run --project evals python -m evals.eval_footage --model gemma4-12b --runs 5
"""

import argparse
import asyncio
import datetime
import json
import math
import statistics
import time
from collections.abc import Callable
from dataclasses import dataclass, field, replace
from itertools import pairwise
from pathlib import Path
from typing import Any

from evals.desktop_agent import (
    AgentFailed,
    AgentMode,
    AgentResult,
    Footage,
    RunLog,
    build_layers,
    run_agent,
)
from evals.support.document import AssetInfo, MediaClip, ProjectDocument, animated
from evals.support.dsl import ProjectBuilder, project
from evals.support.footage import (
    LAYERS,
    CaptionsData,
    FootageIndex,
    LayerName,
    LayerStatus,
    Shot,
    ShotsData,
    SilencesData,
    TranscriptData,
    is_filler,
)
from evals.support.notation import format_timeline
from evals.support.probe import probe
from evals.support.revise_prompt import build_revise_prompt
from evals.support.settings import RESULTS_DIR, get_settings
from evals.support.types import AssetId, Ms
from pydantic import BaseModel

EVAL_DIR = get_settings().eval_dir

Truth = dict[str, Any]


# --- the index, built by the app's analyzers ---


MEASURED: tuple[LayerName, ...] = ("loudness", "motion", "beats", "faces")


async def build_index(name: str, info: AssetInfo, path: Path, captions: bool) -> FootageIndex:
    cache = EVAL_DIR / f"{name}.desktop-index.json"  # delete it to build it again
    if not cache.exists():
        cache.write_text(
            json.dumps(
                {"layers": await build_layers(path, () if captions else {"captions"})}, indent=1
            )
        )
    layers = json.loads(cache.read_text())["layers"]

    def data(layer: str, model: type[BaseModel]) -> Any:
        return model.model_validate(layers[layer]) if layers.get(layer) else None

    shot_data: ShotsData = data("shots", ShotsData) or ShotsData(items=[])  # none in a song
    caption_data: CaptionsData | None = data("captions", CaptionsData)
    texts = caption_data.captions if caption_data else [None] * len(shot_data.items)
    status: dict[LayerName, LayerStatus] = {
        name: "ready" if layers.get(name) else "skipped" for name in LAYERS
    }
    return FootageIndex(
        asset_id=info.id,
        filename=info.original_filename,
        silences=data("silences", SilencesData),
        transcript=data("transcript", TranscriptData),
        shots=[
            s.model_copy(update={"caption": c}) for s, c in zip(shot_data.items, texts, strict=True)
        ],
        status=status,
        measured={name: layers[name] for name in MEASURED if layers.get(name)},
    )


# --- checks on the resulting document (source-time coverage of the single asset) ---


def remaining(doc: ProjectDocument, lo: int, hi: int) -> int:
    """How much of the source range [lo, hi) is still on the timeline."""
    return sum(
        max(0, min(hi, c.source_out_ms) - max(lo, c.source_in_ms)) for c in doc.main_track.clips
    )


def speech_lost(doc: ProjectDocument, talk: Truth, kinds: tuple[str, ...]) -> str | None:
    for seg in talk["segments"]:
        if seg["kind"] in kinds:
            lost = seg["end_ms"] - seg["start_ms"] - remaining(doc, seg["start_ms"], seg["end_ms"])
            if lost > 250:
                return f"lost {lost} ms of speech: {seg['text']!r}"
    return None


def check_silences(
    doc: ProjectDocument, t: Truth, keep: tuple[tuple[int, int], ...] = ()
) -> str | None:
    """Every long pause is cut to at most 300 ms (except those in `keep`), and no speech is lost."""
    for lo, hi in t["talk"]["long_pauses"]:
        if (lo, hi) in keep:
            continue
        if (left := remaining(doc, lo, hi)) > 300:
            return f"pause {lo}-{hi} still has {left} ms"
    return speech_lost(doc, t["talk"], ("speech", "phrase", "filler"))


def check_fillers(doc: ProjectDocument, t: Truth) -> str | None:
    for seg in t["talk"]["segments"]:
        if seg["kind"] == "filler":
            length = seg["end_ms"] - seg["start_ms"]
            if (left := remaining(doc, seg["start_ms"], seg["end_ms"])) > length // 2:
                return f"filler {seg['text']!r} at {seg['start_ms']} still has {left} ms"
    return speech_lost(doc, t["talk"], ("speech", "phrase"))


def check_before_phrase(doc: ProjectDocument, t: Truth) -> str | None:
    phrase = next(s for s in t["talk"]["segments"] if s["kind"] == "phrase")
    clips = doc.main_track.clips
    if not clips or clips[0].timeline_start_ms != 0:
        return "the timeline does not start at 0"
    if abs(clips[0].source_in_ms - phrase["start_ms"]) > 300:
        return f"starts at source {clips[0].source_in_ms}, phrase at {phrase['start_ms']}"
    end = t["talk"]["duration_ms"]
    if remaining(doc, phrase["start_ms"] + 300, end) < end - phrase["start_ms"] - 300 - 250:
        return "content after the phrase was removed"
    return None


def check_delete_shot(doc: ProjectDocument, t: Truth) -> str | None:
    ev = t["event"]
    for i, (lo, hi) in enumerate(ev["shots"]):
        left = remaining(doc, lo, hi)
        if i == ev["event_shot"] and left > 300:
            return f"event shot {lo}-{hi} still has {left} ms"
        if i != ev["event_shot"] and left < hi - lo - 300:
            return f"shot {lo}-{hi} lost {hi - lo - left} ms"
    return None


def check_split_at_event(doc: ProjectDocument, t: Truth) -> str | None:
    ev = t["event"]
    cuts = [c.source_out_ms for c in doc.main_track.clips[:-1]]
    if not any(abs(cut - ev["event"][0]) <= 300 for cut in cuts):
        return f"no cut within 300 ms of {ev['event'][0]} (cuts at {cuts})"
    if remaining(doc, 0, ev["duration_ms"]) < ev["duration_ms"] - 50:
        return "content was removed"
    return None


def check_title(doc: ProjectDocument, t: Truth) -> str | None:
    lo, hi = t["event"]["shots"][0]
    for item in doc.overlay_tracks[-1].items:
        if "intro" in item.text.lower():
            if abs(item.timeline_start_ms - lo) <= 300 and abs(item.timeline_end_ms - hi) <= 300:
                return None
            return f"title at {item.timeline_start_ms}-{item.timeline_end_ms}, shot {lo}-{hi}"
    return "no 'Intro' title"


def pause_before_phrase(t: Truth) -> tuple[int, int]:
    """The long pause that ends where the "Okay so" phrase starts (plan 09 F7)."""
    phrase = next(s for s in t["talk"]["segments"] if s["kind"] == "phrase")
    for lo, hi in t["talk"]["long_pauses"]:
        if hi == phrase["start_ms"]:
            return lo, hi
    raise ValueError(f"truth.json has no long pause ending at {phrase['start_ms']}")


KEEP_PAUSE_MIN_MS = 1000


def check_kept_pause(doc: ProjectDocument, t: Truth) -> str | None:
    """F7 step 2: the pause before "okay so" survives (at least 1000 ms of it), every other pause
    is still cut, and no speech is lost."""
    lo, hi = pause_before_phrase(t)
    if (kept := remaining(doc, lo, hi)) < KEEP_PAUSE_MIN_MS:
        return f"kept only {kept} ms of the {hi - lo} ms pause before 'okay so'"
    return check_silences(doc, t, keep=((lo, hi),))


@dataclass
class Case:
    id: str
    fixture: str
    prompt: str
    check: Callable[[ProjectDocument, Truth], str | None]
    revise: str | None = None
    """Multi-step case (plan 09 F7): `prompt` is proposed and must pass `check`; then this
    feedback revises it (`build_revise_prompt`, Plan mode, same base document) and the revision
    must pass `revise_check`."""
    revise_check: Callable[[ProjectDocument, Truth], str | None] | None = None
    library: dict[str, str] = field(default_factory=dict)
    """More files in the library: fixture to the filename that the agent sees."""
    fps: int = 30
    brief: str = ""
    check_result: Callable[[AgentResult, Truth], str | None] | None = None
    """Also checks the review round (plan 14 §4.3)."""
    build: Callable[[dict[str, "Fixture"], Truth], ProjectBuilder] | None = None
    """Makes the project, in place of `fixture`, `library`, `fps` and `start`."""
    start: list[tuple[int, int]] | None = None
    """Source ranges that are on the timeline at the start. Default: the whole file."""


CASES = [
    Case("F1", "talk", "Cut all the silences", check_silences),
    Case("F2", "talk", "Remove the ums and uhs", check_fillers),
    Case("F3", "talk", "Cut everything before I say 'okay so'", check_before_phrase),
    Case("F4", "event", "Delete the shot where a white square falls", check_delete_shot),
    Case(
        "F5",
        "event",
        "Split the clip right when the white square starts falling",
        check_split_at_event,
    ),
    Case("F6", "event", "Add a title 'Intro' over the first shot", check_title),
    Case(
        "F7",
        "talk",
        "Cut all the silences",
        check_silences,
        revise="keep the pause before 'okay so'",
        revise_check=check_kept_pause,
    ),
]


# --- library, brief and review round (plan 14 §4.8) ---


def shows(clip: MediaClip, lo: int, hi: int) -> int:
    """How much of the clip lies inside a source range."""
    return max(0, min(hi, clip.source_out_ms) - max(lo, clip.source_in_ms))


def check_library_shot(doc: ProjectDocument, t: Truth) -> str | None:
    """L1: the shot with the falling square over the first 3 s, main track unchanged."""
    main = [(c.timeline_start_ms, c.source_in_ms, c.source_out_ms) for c in doc.main_track.clips]
    if main != [(0, 0, t["talk"]["duration_ms"])]:
        return f"main changed: {main}"
    placed = [c for track in doc.video_tracks[1:] for c in track.clips]
    if len(placed) != 1 or placed[0].asset_id != "event":
        return f"upper clips: {[(c.asset_id, c.timeline_start_ms) for c in placed]}"
    clip = placed[0]
    if abs(clip.timeline_start_ms) > 100 or abs(clip.timeline_end_ms - 3000) > 100:
        return f"at {clip.timeline_start_ms}-{clip.timeline_end_ms}, not 0-3000"
    lo, hi = t["event"]["shots"][t["event"]["event_shot"]]
    if (inside := shows(clip, lo, hi)) < 2500:
        return f"only {inside} ms from shot {lo}-{hi} (source {clip.source_in_ms})"
    return None


def check_library_line(doc: ProjectDocument, t: Truth) -> str | None:
    """L2: the "Okay so" sentence at the end of the event, without much around it."""
    phrase = next(s for s in t["talk"]["segments"] if s["kind"] == "phrase")
    clip = doc.main_track.clips[-1]
    if clip.asset_id != "talk":
        return f"the last clip is from {clip.asset_id}"
    if abs(clip.timeline_start_ms - t["event"]["duration_ms"]) > 100:
        return f"starts at {clip.timeline_start_ms}"
    inside = shows(clip, phrase["start_ms"], phrase["end_ms"])
    if (lost := phrase["end_ms"] - phrase["start_ms"] - inside) > 250:
        return f"{lost} ms of the sentence are missing"
    if (extra := clip.duration_ms - inside) > 1000:
        return f"{extra} ms of something else"
    return None


def check_length(doc: ProjectDocument, t: Truth) -> str | None:
    """B1: the brief says at most 15 s."""
    return None if 1000 <= doc.duration_ms <= 15_000 else f"{doc.duration_ms} ms long"


def check_reviewed_cut(at_ms: int, word: str) -> Callable[[AgentResult, Truth], str | None]:
    """R1: the word that the requested cut runs through is repaired, or explained."""

    def check(result: AgentResult, t: Truth) -> str | None:
        if not result.reviewed:
            return "there was no review"
        first = result.document.main_track.clips[0]
        if not at_ms - 500 <= first.source_in_ms <= at_ms + 500:
            return f"starts at source {first.source_in_ms}"
        cut = [issue for issue in result.issues if issue["rule"] == "cut_in_word"]
        if not cut:
            return None
        if abs(first.source_in_ms - at_ms) <= 34 and word.lower() in result.reply.lower():
            return None
        return f"{cut[0]['message']} Reply: {result.reply!r}"

    return check


def check_no_issues(result: AgentResult, t: Truth) -> str | None:
    return None if not result.issues else f"left: {[i['message'] for i in result.issues]}"


def nothing_to_check(doc: ProjectDocument, t: Truth) -> str | None:
    return None


def cut_through_word(talk: FootageIndex) -> tuple[int, str]:
    """Where R1 cuts, and through which word. 5000 ms lies in "we're"; if the index
    puts it elsewhere, the middle of the longest word that starts between 4.5 and 6 s."""
    assert talk.transcript is not None
    words = [w for sentence in talk.transcript.sentences for w in sentence.words]
    for w in words:
        if w.start_ms + 80 < 5000 < w.end_ms - 80:
            return 5000, w.text.strip()
    near = [w for w in words if 4500 <= w.start_ms <= 6000 and w.end_ms - w.start_ms > 160]
    if not near:
        raise ValueError("R1 needs a word of more than 160 ms between 4.5 and 6 s")
    longest = max(near, key=lambda w: w.end_ms - w.start_ms)
    return (longest.start_ms + longest.end_ms) // 2, longest.text.strip()


def more_cases(talk: FootageIndex) -> list[Case]:
    at_ms, word = cut_through_word(talk)
    first = "the first 5 seconds" if at_ms == 5000 else f"the first {at_ms} milliseconds"
    return [
        Case(
            "L1",
            "talk",
            "Put the shot where a white square falls over the first 3 seconds",
            check_library_shot,
            library={"plain": "clip_1.mp4", "event": "clip_2.mp4"},
        ),
        Case(
            "L2",
            "event",
            "At the end, add the part where I say 'okay so'",
            check_library_line,
            library={"talk": "talk.mp4"},
        ),
        Case("B1", "talk", "Tighten this up", check_length, brief="At most 15 seconds long."),
        Case(
            "R1",
            "talk",
            f"Delete {first}",
            nothing_to_check,
            check_result=check_reviewed_cut(at_ms, word),
        ),
        Case(
            "R2",
            "talk",
            "Cut all the silences",
            check_silences,
            fps=60,
            check_result=check_no_issues,
        ),
    ]


# --- an hour of footage (plan 15 §4.9) ---


def spoken(lo: int, hi: int, index: FootageIndex) -> bool:
    """Whether the index has a filler word that covers at least half of this range. Else cutting
    what the index says can't pass `check_fillers`."""
    assert index.transcript is not None
    covered = sum(
        max(0, min(word.end_ms, hi) - max(word.start_ms, lo))
        for sentence in index.transcript.sentences
        for word in sentence.words
        if is_filler(word.text)
    )
    return 2 * covered >= hi - lo


def indexed_fillers(t: Truth, index: FootageIndex) -> Truth:
    """The truth without the fillers that Whisper left out: the agent can't know those."""
    segments = [
        seg
        for seg in t["talk"]["segments"]
        if seg["kind"] != "filler" or spoken(seg["start_ms"], seg["end_ms"], index)
    ]
    return t | {"talk": t["talk"] | {"segments": segments}}


def fillers(t: Truth) -> int:
    return sum(seg["kind"] == "filler" for seg in t["talk"]["segments"])


def check_square(doc: ProjectDocument, t: Truth) -> str | None:
    """G4: the falling square is gone, with at most 10 s of other footage."""
    lo, hi = t["talk"]["event"]
    if (left := remaining(doc, lo, hi)) > 300:
        return f"{left} ms of the square are left"
    end = t["talk"]["duration_ms"]
    lost = end - (hi - lo) - remaining(doc, 0, lo) - remaining(doc, hi, end)
    return f"{lost} ms of other footage are gone" if lost > 10_000 else None


def check_topic(number: int) -> Callable[[ProjectDocument, Truth], str | None]:
    """G5: at least 95 % of the topic is left, and at most 30 s of the others."""

    def check(doc: ProjectDocument, t: Truth) -> str | None:
        topic = t["talk"]["topics"][number]
        lo, hi = topic["start_ms"], topic["end_ms"]
        inside = remaining(doc, lo, hi)
        others = remaining(doc, 0, t["talk"]["duration_ms"]) - inside
        if inside < 0.95 * (hi - lo) or others > 30_000:
            return f"{inside} of {hi - lo} ms of the topic are left, and {others} ms of others"
        return None

    return check


def between_pauses(t: Truth) -> list[tuple[int, int]]:
    """What is left once every long pause is cut: more than 300 clips."""
    edges = [0, *(at for pause in t["talk"]["long_pauses"] for at in pause)]
    edges.append(t["talk"]["duration_ms"])
    return [(lo, hi) for lo, hi in zip(edges[::2], edges[1::2], strict=True) if hi > lo]


def check_last_sentence(doc: ProjectDocument, t: Truth) -> str | None:
    """G6: the last sentence is gone, and at most 1 s of others."""
    last = t["talk"]["segments"][-1]
    if (left := remaining(doc, last["start_ms"], last["end_ms"])) > 250:
        return f"{left} ms of the last sentence are left"
    others = sum(min(hi, last["start_ms"]) - lo for lo, hi in between_pauses(t))
    lost = others - remaining(doc, 0, last["start_ms"])
    return f"{lost} ms of others are gone" if lost > 1000 else None


def long_cases(t: Truth, index: FootageIndex) -> list[Case]:
    """`t` has the truth of `long` in the place of `talk`, as the checks expect it."""
    phrase = next(s["text"] for s in t["talk"]["segments"] if s["kind"] == "phrase")
    topic = t["talk"]["topics"][3]["name"]
    return [
        Case("G1", "long", "Cut all the silences", check_silences),
        Case(
            "G2",
            "long",
            "Remove the ums and uhs",
            lambda doc, truth: check_fillers(doc, indexed_fillers(truth, index)),
        ),
        Case("G3", "long", f"Cut everything before I say '{phrase}'", check_before_phrase),
        Case("G4", "long", "Delete the part where a white square falls", check_square),
        Case("G5", "long", f"Keep only the part about {topic}", check_topic(3)),
        Case(
            "G6",
            "long",
            "Delete the last sentence",
            check_last_sentence,
            start=between_pauses(t),
        ),
    ]


# --- an edit to music (plan 10 §5) ---

ACTION_CLIP_MS = 5000


def action_captions(fixture: "Fixture", moments: list[dict[str, Any]]) -> "Fixture":
    """The analyzers' index with captions that name the moments in each shot: the picture shows no
    crash, only a test pattern."""

    def caption(shot: Shot) -> str:
        inside = [
            m["caption"]
            for m in moments
            if m["file"] == fixture.info.id and shot.start_ms <= m["at_ms"] < shot.end_ms
        ]
        return f"{', then '.join(inside).capitalize()}." if inside else "Nothing happens."

    shots = [s.model_copy(update={"caption": caption(s)}) for s in fixture.index.shots or []]
    status: dict[LayerName, LayerStatus] = {**fixture.index.status, "captions": "ready"}
    return replace(fixture, index=replace(fixture.index, shots=shots, status=status))


def nine_moments(fixtures: dict[str, "Fixture"], t: Truth) -> ProjectBuilder:
    """Moment `i` is at `5i + 2.5` s of a video of 45 s; the whole song is under it."""
    builder = project(width=1280, height=720, fps=30)
    for i, moment in enumerate(t["action"]["moments"]):
        at, half = moment["at_ms"], ACTION_CLIP_MS // 2
        info = fixtures[moment["file"]].info
        builder.clip(f"clip{i}", asset=info, src=(Ms(at - half), Ms(at + half)))
    builder.audio_track("music", name="Music", sync_lock=False)
    return builder.clip("song1", asset=fixtures["song"].info)


def empty_with_song(fixtures: dict[str, "Fixture"], t: Truth) -> ProjectBuilder:
    builder = project(width=1280, height=720, fps=30)
    for name in ("action1", "action2", "action3", "song"):
        builder.asset(fixtures[name].info)
    return builder


def check_music_edit(doc: ProjectDocument, t: Truth) -> str | None:
    """H1: 45 s of the most intense moments, with every cut on a beat of the song."""
    songs = [(x, c) for x in doc.audio_tracks for c in x.clips if c.asset_id == "song"]
    if not songs:
        return "the song is not on an audio track"
    if songs[0][0].sync_lock:
        return "the song's track has sync_lock on"
    clips = sorted(
        (c for x in doc.video_tracks for c in x.clips), key=lambda c: c.timeline_start_ms
    )
    if not clips:
        return "there are no clips"
    end = max(clip.timeline_end_ms for clip in clips)
    if abs(end - 45_000) > 500:
        return f"the video is {end} ms long"
    offset = songs[0][1].timeline_start_ms - songs[0][1].source_in_ms
    beat = t["action"]["beat_ms"]
    for clip in clips:
        away = (clip.timeline_start_ms - offset + beat // 2) % beat - beat // 2
        if abs(away) > 50:
            return f"the cut at {clip.timeline_start_ms} is {away} ms from a beat"
    if len({clip.asset_id for clip in clips}) < 2:
        return "only one file is used"
    for clip in clips:
        if not any(
            m["file"] == clip.asset_id
            and clip.source_in_ms <= m["at_ms"] + 1500
            and clip.source_out_ms >= m["at_ms"] - 1500
            for m in t["action"]["moments"]
        ):
            return f"{clip.asset_id} {clip.source_in_ms}-{clip.source_out_ms} shows no moment"
    return None


def check_zoomed(doc: ProjectDocument, t: Truth) -> str | None:
    """H3: the scale is at least 110 at every impact. Clips that lie away from one stay at 100."""
    impacts = [m for m in t["action"]["moments"] if m["caption"] == "an impact"]
    for clip in (c for x in doc.video_tracks for c in x.clips):
        zoom = animated(clip, "scale_percent")
        near = [
            m
            for m in impacts
            if clip.asset_id == m["file"]
            and m["at_ms"] - ACTION_CLIP_MS <= clip.source_in_ms <= m["at_ms"] + ACTION_CLIP_MS
        ]
        for m in near:
            if clip.source_in_ms <= m["at_ms"] < clip.source_out_ms:
                scale = zoom.value_at(m["at_ms"]) if zoom else clip.scale_percent or 100
                if scale < 110:
                    return f"{clip.id} shows an impact at a scale of {scale}"
        if not near and (zoom or (clip.scale_percent or 100) != 100):
            return f"{clip.id} shows no impact and is zoomed"
    return None


def check_fading_title(doc: ProjectDocument, t: Truth) -> str | None:
    """H6: a title that fades in over the first second and stays."""
    titles = [i for x in doc.overlay_tracks for i in x.items if "highlights" in i.text.lower()]
    if len(titles) != 1:
        return f"{len(titles)} titles"
    title = titles[0]
    fade = animated(title, "opacity_percent")
    if title.timeline_start_ms != 0:
        return f"starts at {title.timeline_start_ms}"
    if not fade:
        return "it doesn't fade in"
    if fade.value_at(0) > 10 or fade.value_at(799) >= 100:
        return f"opacity {fade.value_at(0)} at the start, {fade.value_at(799)} after 0.8 s"
    late = [at for at in range(1200, title.duration_ms, 100) if fade.value_at(at) < 100]
    return f"opacity {fade.value_at(late[0])} at {late[0]} ms" if late else None


def check_slow_moment(doc: ProjectDocument, t: Truth) -> str | None:
    """H2: 0:12 of the video is 40.5 s of action1. Only what was within 9 to 15 s is slowed."""
    moments = t["action"]["moments"]
    found = False
    for clip in doc.main_track.clips:
        lo, hi = clip.source_in_ms, clip.source_out_ms
        if clip.asset_id == "action1" and lo <= 40_500 < hi:
            found = True
            if clip.speed_percent != 50:
                return f"{clip.id} holds the moment and has speed {clip.speed_percent}"
        if clip.speed_percent == 100:
            continue
        for i, moment in enumerate(moments):  # where this was on the timeline before
            start = moment["at_ms"] - ACTION_CLIP_MS // 2
            if clip.asset_id != moment["file"] or not start <= lo < start + ACTION_CLIP_MS:
                continue
            was = i * ACTION_CLIP_MS + lo - start
            if was < 9000 or was + hi - lo > 15_000:
                return f"{clip.id}, before at {was}-{was + hi - lo}, was slowed too"
    return None if found else "the moment is gone"


def check_flash(doc: ProjectDocument, t: Truth) -> str | None:
    """H4: one flash of white, on the song's drop."""
    playing = [
        (clip.timeline_start_ms, clip.transition_in)
        for clips in [track.clips for track in doc.video_tracks]
        for before, clip in pairwise(clips)
        if clip.transition_in
        and clip.timeline_start_ms - before.timeline_end_ms <= doc.min_duration_ms
    ]
    if len(playing) != 1:
        return f"{len(playing)} transitions"
    at, transition = playing[0]
    if transition.type not in ("flash", "dip_to_white") or not 50 <= transition.duration_ms <= 600:
        return f"{transition.type} of {transition.duration_ms} ms"
    away = at - t["action"]["drop_ms"]
    return None if abs(away) <= 100 else f"the flash is {away} ms from the drop"


def check_shaken(doc: ProjectDocument, t: Truth) -> str | None:
    """H5: the crash shakes, and no other moment."""
    found = False
    for clip in (c for x in doc.video_tracks for c in x.clips):
        for m in t["action"]["moments"]:
            if (
                clip.asset_id != m["file"]
                or not clip.source_in_ms <= m["at_ms"] < clip.source_out_ms
            ):
                continue
            crash = m["caption"] == "a crash"
            found = found or crash
            if crash != bool(clip.shake_percent):
                return f"{clip.id} shows {m['caption']} and shakes by {clip.shake_percent or 0}"
    return None if found else "the crash is gone"


def check_music(doc: ProjectDocument, t: Truth) -> str | None:
    """H7: the song at 70 %, faded out at the end of the video, and no other sound."""
    songs = [c for track in doc.audio_tracks for c in track.clips if c.asset_id == "song"]
    if not songs:
        return "the song is gone"
    if any(clip.volume_percent != 70 for clip in songs):
        return f"volumes {[clip.volume_percent for clip in songs]}"
    last = max(songs, key=lambda clip: clip.timeline_end_ms)
    if not 2900 <= (last.fade_out_ms or 0) <= 3100:
        return f"fades out over {last.fade_out_ms} ms"
    if abs(last.timeline_end_ms - 45_000) > 500:
        return f"the song ends at {last.timeline_end_ms}"
    loud = [c.id for x in doc.video_tracks if not x.muted for c in x.clips if not c.muted]
    return f"not muted: {loud}" if loud else None


def action_cases() -> list[Case]:
    def case(name: str, prompt: str, check: Callable[[ProjectDocument, Truth], str | None]) -> Case:
        return Case(name, "action", prompt, check, build=nine_moments)

    return [
        Case(
            "H1",
            "action",
            "Make a 45-second edit of my clips to this song, cut on the beat, using the most "
            "intense moments.",
            check_music_edit,
            build=empty_with_song,
        ),
        case("H3", "Zoom in on every impact.", check_zoomed),
        case("H4", "Flash white on the drop.", check_flash),
        case("H5", "Shake the screen on the crash.", check_shaken),
        case(
            "H6",
            "Add a big title 'HIGHLIGHTS' that fades in over the first second.",
            check_fading_title,
        ),
        case("H2", "Slow the moment around 0:12 to half speed.", check_slow_moment),
        case(
            "H7",
            "Music at 70 %, fade it out over the last 3 seconds, and mute the clip audio.",
            check_music,
        ),
    ]


@dataclass
class Outcome:
    passed: bool
    seconds: float
    looks: int
    note: str = ""


@dataclass
class Report:
    case: Case
    outcomes: list[Outcome] = field(default_factory=list)


@dataclass
class Fixture:
    info: AssetInfo
    path: Path
    index: FootageIndex


async def load_fixture(filename: str, captions: bool = True) -> Fixture:
    path = EVAL_DIR / filename
    name = path.stem
    facts = await probe(path)
    info = AssetInfo(
        id=AssetId(name),
        duration_ms=Ms(facts.duration_ms),
        width=facts.width,
        height=facts.height,
        fps_num=facts.fps_num,
        fps_den=facts.fps_den,
        has_audio=facts.has_audio,
        original_filename=filename,
        has_video=facts.has_video,
    )
    return Fixture(info, path, await build_index(name, info, path, captions))


async def run_once(
    case: Case,
    fixtures: dict[str, Fixture],
    truth: Truth,
    model: str,
    vision: bool,
    log: RunLog,
) -> Outcome:
    if case.build:
        builder = case.build(fixtures, truth)
    else:
        fx = fixtures[case.fixture]
        builder = project(width=1280, height=720, fps=case.fps)
        for number, (lo, hi) in enumerate(case.start or [(0, fx.info.duration_ms)], 1):
            builder.clip(f"{case.fixture}{number}", asset=fx.info, src=(Ms(lo), Ms(hi)))
        for name, filename in case.library.items():
            builder.asset(replace(fixtures[name].info, original_filename=filename))
    doc, assets = builder.build()
    indexes = {
        key: replace(fixtures[key].index, filename=asset.original_filename)
        for key, asset in assets.items()
    }
    paths = {key: fixtures[key].path for key in assets}
    footage = Footage(
        indexes=indexes,
        media=paths if vision else None,
        view_calls=get_settings().agent_max_view_calls if vision else 0,
    )
    started = time.monotonic()
    mode: AgentMode = "propose" if case.revise else "apply"
    looks = 0
    request = (case.id, case.prompt)  # the run that is under way
    try:
        result = await run_agent(
            case.prompt,
            doc,
            assets,
            model,
            footage=footage,
            max_llm_calls=16,
            timeout_s=300,
            mode=mode,
            brief=case.brief,
        )
        log.save(*request, result)
        looks += len(result.looked_at)
        problem = case.check(result.document, truth)
        if problem is None and case.check_result:
            problem = case.check_result(result, truth)
        if problem is None and case.revise and case.revise_check:
            # F7: revise the proposal on the same base document, as a Revise job would.
            prompt = build_revise_prompt(
                case.prompt,
                [case.revise],
                result.reply,
                result.operations,
                stale=False,
            )
            request = (f"{case.id}r", prompt)
            result = await run_agent(
                prompt,
                doc,
                assets,
                model,
                footage=footage,
                max_llm_calls=16,
                timeout_s=300,
                mode="propose",
                brief=case.brief,
            )
            log.save(*request, result)
            looks += len(result.looked_at)
            problem = case.revise_check(result.document, truth)
            if problem:
                problem = f"revision: {problem}"
    except AgentFailed as err:
        log.save(*request, err)
        looks += len(err.details.get("looked_at", []))
        return Outcome(False, time.monotonic() - started, looks, f"{err.code}: {err.message}")
    note = problem or ""
    if problem:
        note += f" | timeline: {format_timeline(result.document).replace(chr(10), ' / ')}"
    return Outcome(problem is None, time.monotonic() - started, looks, note)


NEEDS_VISION = {"F4", "F5", "G4"}
"""Cases that need frames or exact visual timing: reported but not gated without vision."""


async def evaluate(
    model: str, runs: int, parallel: int, vision: bool, log: RunLog, only: set[str]
) -> list[Report]:
    truth: Truth = json.loads((EVAL_DIR / "truth.json").read_text())
    fixtures = {name: await load_fixture(f"{name}.mp4") for name in ("talk", "event", "plain")}
    gate = asyncio.Semaphore(parallel)
    cases = CASES + more_cases(fixtures["talk"].index)
    square = (fixtures["event"].index.shots or [])[truth["event"]["event_shot"]].caption or ""
    if "square" not in square.lower():
        print(f"L1 can't run: the caption of its shot names no square: {square!r}")
        cases = [case for case in cases if case.id != "L1"]
    if (EVAL_DIR / "long.mp4").exists():
        fixtures["long"] = await load_fixture("long.mp4")
        long_truth = truth | {"talk": truth["long"]}
        cases += long_cases(long_truth, fixtures["long"].index)
        known = indexed_fillers(long_truth, fixtures["long"].index)
        print(f"long.mp4: the index has {fillers(known)} of {fillers(long_truth)} fillers")
    if "action" in truth:
        for name in ("action1", "action2", "action3"):
            loaded = await load_fixture(f"{name}.mp4", captions=False)
            fixtures[name] = action_captions(loaded, truth["action"]["moments"])
        fixtures["song"] = await load_fixture("song.m4a")
        cases += action_cases()
    if only:
        cases = [case for case in cases if case.id in only]
    reports = [Report(case) for case in cases]

    async def one(report: Report) -> None:
        async with gate:
            t = truth | {"talk": truth["long"]} if report.case.fixture == "long" else truth
            outcome = await run_once(report.case, fixtures, t, model, vision, log)
        report.outcomes.append(outcome)
        mark = "pass" if outcome.passed else "FAIL"
        print(
            f"[{mark}] {report.case.id} {report.case.prompt} ({outcome.seconds:.0f}s, "
            f"{outcome.looks} looks) {outcome.note}",
            flush=True,
        )

    await asyncio.gather(*(one(r) for r in reports for _ in range(runs)))
    return reports


def write_report(
    model: str,
    runs: int,
    reports: list[Report],
    vision: bool,
    log: RunLog,
) -> Path:
    today = datetime.date.today().isoformat()
    suffix = "" if vision else "-novision"
    path = RESULTS_DIR / f"footage-eval-{today}-{model}{suffix}.md"
    bar = max(1, round(runs * 0.8))

    def gated(report: Report) -> bool:
        return vision or report.case.id not in NEEDS_VISION

    all_pass = all(sum(o.passed for o in r.outcomes) >= bar for r in reports if gated(r))
    title = f"# Footage evaluation: {model} ({today})" + ("" if vision else " (no vision)")
    lines = [
        title,
        "",
        "Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and "
        "`event.mp4` (four generated shots; a white square falls at 12.0 s), from "
        "`evals/make_eval_fixtures.py`. Index built by the app's analyzers "
        f"(captions by `{get_settings().llm_vision_model}`).",
        "",
        f"{runs} runs per case; pass bar: at least {bar}/{runs}. "
        f"Overall: **{'PASS' if all_pass else 'FAIL'}**."
        + (
            ""
            if vision
            else f" Without vision, {', '.join(sorted(NEEDS_VISION))} are not gated (needs vision)."
        ),
        "",
        "| Case | Request | Passed | Median time | Median looks | Failure notes |",
        "|---|---|---|---|---|---|",
    ]
    for report in reports:
        passed = sum(o.passed for o in report.outcomes)
        times = sorted(o.seconds for o in report.outcomes)
        looks = sorted(o.looks for o in report.outcomes)
        notes = "; ".join(sorted({o.note.split(" | ")[0] for o in report.outcomes if not o.passed}))
        lines.append(
            f"| {report.case.id}{'' if gated(report) else ' (not gated)'} | "
            f"{report.case.prompt} | {passed}/{runs} | "
            f"{times[len(times) // 2]:.0f} s | {looks[len(looks) // 2]} | "
            f"{notes.replace('|', '/')} |"
        )
    lines += log.summary()
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


# --- the demo chain (plan 11 §4.2) ---

BROLL = AssetId("broll")


async def load_broll() -> Fixture:
    """`broll.mp4` is a byte copy of `event.mp4` (made by `make_eval_fixtures assemble`), so it
    reuses event's cached index under the B-roll's own id and filename."""
    event = await load_fixture("event.mp4")
    info = replace(event.info, id=BROLL, original_filename="broll.mp4")
    index = replace(event.index, asset_id=BROLL, filename="broll.mp4")
    return Fixture(info, EVAL_DIR / "broll.mp4", index)


def check_clean(doc: ProjectDocument, t: Truth) -> str | None:
    """C1: every long pause cut to at most 300 ms, every filler to at most half its length, and
    at most 250 ms lost from any speech or phrase segment (fillers are not speech here)."""
    for lo, hi in t["talk"]["long_pauses"]:
        if (left := remaining(doc, lo, hi)) > 300:
            return f"pause {lo}-{hi} still has {left} ms"
    return check_fillers(doc, t)


def phrase_intervals(doc: ProjectDocument, t: Truth) -> list[tuple[int, int]]:
    """Timeline intervals where main-track clips show source time inside the phrase."""
    phrase = next(s for s in t["talk"]["segments"] if s["kind"] == "phrase")
    spans = []
    for c in doc.main_track.clips:
        lo, hi = max(c.source_in_ms, phrase["start_ms"]), min(c.source_out_ms, phrase["end_ms"])
        if lo < hi:
            offset = c.timeline_start_ms - c.source_in_ms
            spans.append((lo + offset, hi + offset))
    return sorted(spans)


def check_broll(doc: ProjectDocument, before: ProjectDocument, t: Truth) -> str | None:
    """C2: exactly one B-roll clip, on a video track above the main track, covering at least 80 %
    of the phrase's timeline span and extending at most 1000 ms beyond it; main track unchanged."""
    main = doc.main_track
    placed: list[tuple[str, MediaClip]] = [
        (track.name, c) for track in doc.clip_tracks for c in track.clips if c.asset_id == BROLL
    ]
    if len(placed) != 1:
        return f"{len(placed)} B-roll clips, expected exactly 1"
    track_name, clip = placed[0]
    upper = [track.name for track in doc.video_tracks if track.id != main.id]
    if track_name not in upper:
        return f"B-roll clip is on {track_name!r}, not a video track above the main track"
    if main != before.main_track:
        return "C2 changed the main track"
    spans = phrase_intervals(doc, t)
    if not spans:
        return "the phrase is not on the timeline"
    total = sum(hi - lo for lo, hi in spans)
    start, end = clip.timeline_start_ms, clip.timeline_end_ms
    covered = sum(max(0, min(hi, end) - max(lo, start)) for lo, hi in spans)
    first, last = spans[0][0], spans[-1][1]
    where = f"B-roll {start}-{end}, phrase {first}-{last}"
    if covered < 0.8 * total:
        return f"covers {covered} of {total} ms of the phrase ({where})"
    if start < first - 1000 or end > last + 1000:
        return f"extends more than 1000 ms beyond the phrase ({where})"
    return None


def check_demo_title(doc: ProjectDocument, before: ProjectDocument, t: Truth) -> str | None:
    """C3: exactly one new text item "Three editing tricks" at 0 for 3 s; nothing else changed
    (apart from a new overlay track holding it)."""
    old = {item.id for track in before.overlay_tracks for item in track.items}
    new = [
        (track.id, item)
        for track in doc.overlay_tracks
        for item in track.items
        if item.id not in old
    ]
    if len(new) != 1:
        return f"{len(new)} new text items, expected exactly 1"
    track_id, item = new[0]
    if item.text.strip().strip("'\"‘’“”").lower() != "three editing tricks":
        return f"title text is {item.text!r}"
    if abs(item.timeline_start_ms) > 50 or abs(item.duration_ms - 3000) > 100:
        return f"title at {item.timeline_start_ms} for {item.duration_ms} ms"
    before_tracks = {track.id for track in before.tracks}
    rest = doc.model_copy(deep=True)
    for track in rest.overlay_tracks:
        track.items = [i for i in track.items if i.id != item.id]
    if track_id not in before_tracks:
        rest.tracks = [track for track in rest.tracks if track.id != track_id]
    if rest != before:
        return "C3 changed more than the title"
    return None


@dataclass
class Step:
    id: str
    mode: AgentMode
    prompt: str
    check: Callable[[ProjectDocument, ProjectDocument, Truth], str | None]


CHAIN = [
    Step(
        "C1",
        "propose",
        "Cut all the silences and the ums and uhs",
        lambda d, b, t: check_clean(d, t),
    ),
    Step(
        "C2",
        "apply",
        "Put the B-roll over the part where I say the second trick is to start with your best line",
        check_broll,
    ),
    Step(
        "C3",
        "apply",
        "Add a title 'Three editing tricks' for the first 3 seconds",
        check_demo_title,
    ),
]


@dataclass
class ChainRun:
    steps: list[Outcome] = field(default_factory=list)
    """Outcomes of the steps that ran; a failed step ends the chain."""

    @property
    def passed(self) -> bool:
        return len(self.steps) == len(CHAIN) and all(o.passed for o in self.steps)


async def run_chain(
    talk: Fixture, broll: Fixture, truth: Truth, model: str, log: RunLog
) -> ChainRun:
    doc, assets = (
        project(width=1920, height=1080, fps=60)
        .clip("talk1", asset=talk.info)
        .asset(broll.info)
        .build()
    )
    footage = Footage(indexes={talk.info.id: talk.index, BROLL: broll.index})
    run = ChainRun()
    for step in CHAIN:
        started = time.monotonic()
        try:
            result = await run_agent(
                step.prompt,
                doc,
                assets,
                model,
                footage=footage,
                max_llm_calls=16,
                timeout_s=300,
                mode=step.mode,
            )
        except AgentFailed as err:
            log.save(step.id, step.prompt, err)
            run.steps.append(
                Outcome(False, time.monotonic() - started, 0, f"{err.code}: {err.message}")
            )
            return run
        seconds = time.monotonic() - started
        log.save(step.id, step.prompt, result)
        problem = step.check(result.document, doc, truth)
        if problem:
            timeline = format_timeline(result.document).replace(chr(10), " / ")
            run.steps.append(Outcome(False, seconds, 0, f"{problem} | timeline: {timeline}"))
            return run
        run.steps.append(Outcome(True, seconds, 0))
        doc = result.document
    return run


async def evaluate_demo(model: str, runs: int, parallel: int, log: RunLog) -> list[ChainRun]:
    truth: Truth = json.loads((EVAL_DIR / "truth.json").read_text())
    talk, broll = await load_fixture("talk.mp4"), await load_broll()
    gate = asyncio.Semaphore(parallel)
    results: list[ChainRun] = []

    async def one() -> None:
        async with gate:
            run = await run_chain(talk, broll, truth, model, log)
        results.append(run)
        marks = " ".join(
            f"{step.id}:{'pass' if o.passed else 'FAIL'}({o.seconds:.0f}s)"
            for step, o in zip(CHAIN, run.steps, strict=False)
        )
        failed = next((o.note for o in run.steps if not o.passed), "")
        print(f"[{'pass' if run.passed else 'FAIL'}] chain {marks} {failed}", flush=True)

    await asyncio.gather(*(one() for _ in range(runs)))
    return results


def write_demo_report(model: str, runs: int, results: list[ChainRun], log: RunLog) -> Path:
    today = datetime.date.today().isoformat()
    path = RESULTS_DIR / f"demo-eval-{today}-{model}.md"
    bar = math.ceil(0.8 * runs)
    full = sum(r.passed for r in results)
    lines = [
        f"# Demo-chain evaluation: {model} ({today})",
        "",
        "Plan 11 §4.2. Fixtures: synthetic `talk.mp4` on the main track at 0 and `broll.mp4` (a "
        "copy of `event.mp4`) in the library, 1920x1080 at 60 fps, vision off. Each step runs "
        "the real agent on the previous step's result; a failed step ends the chain.",
        "",
        f"{runs} runs; bar: at least {bar}/{runs} full chains. Full chains passed: "
        f"**{full}/{runs}**, overall **{'PASS' if full >= bar else 'FAIL'}**.",
        "",
        "| Step | Mode | Prompt | Passed | Ran | Median time |",
        "|---|---|---|---|---|---|",
    ]
    for i, step in enumerate(CHAIN):
        ran = [r.steps[i] for r in results if len(r.steps) > i]
        passed = sum(o.passed for o in ran)
        median = f"{statistics.median(o.seconds for o in ran):.0f} s" if ran else "-"
        mode = "Plan" if step.mode == "propose" else "Normal"
        lines.append(
            f"| {step.id} | {mode} | {step.prompt} | {passed}/{runs} | {len(ran)} | {median} |"
        )
    failures = [
        (n, CHAIN[len(r.steps) - 1].id, r.steps[-1].note)
        for n, r in enumerate(results, 1)
        if not r.passed
    ]
    lines += ["", "First failure per failed run:", ""]
    lines += [f"- run {n}, {sid}: {note}" for n, sid, note in failures] or ["- none"]
    lines += log.summary()
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", default=get_settings().llm_agent_model)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--parallel", type=int, default=3)
    parser.add_argument(
        "--vision",
        action=argparse.BooleanOptionalAction,
        default=get_settings().llm_agent_vision,
        help="give the agent frames (view_frames); only for models that accept images",
    )
    parser.add_argument(
        "--demo", action="store_true", help="run only the demo chain (plan 11), vision off"
    )
    parser.add_argument("--cases", default="", help="only these, for example L1,R1")
    args = parser.parse_args()
    log = RunLog(EVAL_DIR)
    if args.demo:
        chains = asyncio.run(evaluate_demo(args.model, args.runs, args.parallel, log))
        path = write_demo_report(args.model, args.runs, chains, log)
        print(f"\nreport: {path}\n" + path.read_text())
        return
    only = {name for name in args.cases.split(",") if name}
    reports = asyncio.run(evaluate(args.model, args.runs, args.parallel, args.vision, log, only))
    path = write_report(args.model, args.runs, reports, args.vision, log)
    print(f"\nreport: {path}\n" + path.read_text())


if __name__ == "__main__":
    main()
