"""Agent evaluation: 40 requests on made-up projects, against the real model.

Checks the resulting document, not the exact tool calls. Needs no media files. Each case runs
twice, and three times more if the two disagree; then it has to pass 4 of 5. From the repo root:

    uv run --project evals python -m evals.eval_agent --model gemma4-12b
"""

import argparse
import asyncio
import datetime
import math
import re
import time
from collections.abc import Callable
from dataclasses import dataclass, field, replace
from pathlib import Path

from evals.desktop_agent import AgentFailed, Footage, RunLog, run_agent
from evals.support.document import (
    Animation,
    AssetInfo,
    Mask,
    MaskArea,
    ProjectDocument,
    TextItem,
    animated,
)
from evals.support.dsl import ProjectBuilder, a, project, s, still
from evals.support.footage import (
    LAYERS,
    FootageIndex,
    Sentence,
    Silence,
    SilencesData,
    TranscriptData,
    Word,
)
from evals.support.notation import format_timeline
from evals.support.settings import RESULTS_DIR, get_settings
from evals.support.types import AssetId, TrackId

A1, A2, A3 = a("a1", s(15)), a("a2", s(20)), a("a3", s(10))

BROLL = a("b-roll", s(10))
MUSIC = a("music", s(60), has_video=False)
LOGO = still("logo", width=512, height=512, transparent_permille=600)
PHOTOS = [still(f"photo-{i}", width=4032, height=3024) for i in range(1, 5)]

SPOKEN = {
    A1.id: "Hello and welcome back to the garden show. Today we plant three young apple trees.",
    A2.id: "First we dig a hole that is twice as wide as the roots. Then we add some good soil.",
    A3.id: "Water the trees every evening. See you next week!",
}


def _index(asset_id: AssetId, sentences: list[str], end_ms: int) -> FootageIndex:
    """Sentences that begin every 6 s, with 300 ms for each word; the rest is silent."""
    said, silences, silent_from = [], [], 0
    for i, sentence in enumerate(sentences):
        start = 1000 + 6000 * i
        words = [
            Word(start_ms=start + 300 * n, end_ms=start + 300 * (n + 1), text=f" {word}")
            for n, word in enumerate(sentence.split())
        ]
        silences.append(Silence(start_ms=silent_from, end_ms=start))
        silent_from = words[-1].end_ms
        said.append(Sentence(start_ms=start, end_ms=silent_from, text=sentence, words=words))
    silences.append(Silence(start_ms=silent_from, end_ms=end_ms))
    return FootageIndex(
        asset_id=asset_id,
        filename=f"{asset_id}.mp4",
        silences=SilencesData(items=silences),
        transcript=TranscriptData(language="en", sentences=said),
        shots=None,
        status={
            name: "ready" if name in ("silences", "transcript") else "skipped" for name in LAYERS
        },
    )


def _sentences(text: str) -> list[str]:
    return [
        part.strip() + text[text.index(part) + len(part)] for part in re.split(r"[.!]", text)[:-1]
    ]


SPEECH = Footage(
    indexes={
        name: _index(name, _sentences(text), end)
        for (name, text), end in zip(SPOKEN.items(), (15000, 20000, 10000), strict=True)
    }
)

CLIP_LUFS = {A1.id: -16.0, A2.id: -28.0, A3.id: -22.0}
"""How loud the files are, with silences and all: every window has the same."""

UNEVEN_SPEECH = Footage(
    indexes={
        name: replace(
            index,
            status={**index.status, "loudness": "ready"},
            measured={
                "loudness": {
                    "whole_db10": round(CLIP_LUFS[name] * 10),
                    "windows": [round(CLIP_LUFS[name] * 10)] * 200,
                }
            },
        )
        for name, index in SPEECH.indexes.items()
    }
)

FACES = Footage(
    indexes={
        name: replace(
            index,
            status={**index.status, "faces": "ready"},
            measured={
                "faces": {
                    "faces": [
                        {
                            "id": 1,
                            "boxes": [
                                {"at_ms": at_ms, "x": 700, "y": 400, "width": 120, "height": 210}
                                for at_ms in range(0, 20000, 200)
                            ],
                        }
                    ],
                    "cuts": [],
                }
            },
        )
        for name, index in SPEECH.indexes.items()
    }
)
"""One person to the right of the middle, in every file from beginning to end."""

Segments = list[tuple[int, int, str, int]]


def start_project(with_title: bool = False, long_first: bool = False) -> ProjectBuilder:
    """c1 a1 0-15s, c2 a2 15-35s, c3 a3 35-45s (+ title t1 "Intro" 0-3s). With `long_first`, a1
    goes on for 5 s after c1."""
    first = a("a1", s(20)) if long_first else A1
    builder = (
        project()
        .clip("c1", asset=first, src=(s(0), s(15)))
        .clip("c2", asset=A2)
        .clip("c3", asset=A3)
    )
    return builder.text("t1", "Intro", at=s(0), dur=s(3)) if with_title else builder


def segments(doc: ProjectDocument) -> Segments:
    """Clips as (start, end, asset, source_in), ignoring ids (the agent may create new ones)."""
    return [
        (c.timeline_start_ms, c.timeline_end_ms, c.asset_id, c.source_in_ms)
        for c in doc.main_track.clips
    ]


ORIGINAL: Segments = [(0, 15000, "a1", 0), (15000, 35000, "a2", 0), (35000, 45000, "a3", 0)]


def texts(doc: ProjectDocument) -> list[tuple[str, int, int]]:
    return [
        (t.text.strip().strip("'\"").lower(), t.timeline_start_ms, t.duration_ms)
        for t in doc.overlay_tracks[-1].items
    ]


def video_is(expected: Segments) -> Callable[[ProjectDocument, int], str | None]:
    def check(doc: ProjectDocument, applied: int) -> str | None:
        got = segments(doc)
        return None if got == expected else f"video {got} != {expected}"

    return check


def check_title(doc: ProjectDocument, applied: int) -> str | None:
    if segments(doc) != ORIGINAL:
        return "video changed"
    return None if texts(doc) == [("intro", 0, 3000)] else f"texts {texts(doc)}"


def check_retitle(doc: ProjectDocument, applied: int) -> str | None:
    if segments(doc) != ORIGINAL:
        return "video changed"
    return None if texts(doc) == [("welcome", 0, 3000)] else f"texts {texts(doc)}"


def check_captions(doc: ProjectDocument, applied: int) -> str | None:
    if segments(doc) != ORIGINAL:
        return "video changed"
    found = {(text, start) for text, start, _ in texts(doc)}
    missing = {("part 1", 0), ("part 2", 15000)} - found
    return None if not missing else f"missing {missing}; texts {texts(doc)}"


def check_unsupported(doc: ProjectDocument, applied: int) -> str | None:
    return None if applied == 0 and segments(doc) == ORIGINAL else "the project was changed"


def check_dissolve(doc: ProjectDocument, applied: int) -> str | None:
    """Case 10: at least one of the two cuts has a dissolve, and nothing else changed."""
    clips = doc.main_track.clips
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    types = [clip.transition_in.type if clip.transition_in else None for clip in clips]
    return None if types[0] is None and "dissolve" in types[1:] else f"transitions {types}"


def check_whip_pans(doc: ProjectDocument, applied: int) -> str | None:
    """Case 26: every cut of Main has a whip pan, and nothing else changed."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    types = [c.transition_in.type if c.transition_in else None for c in doc.main_track.clips]
    return None if types == [None, "whip", "whip"] else f"transitions {types}"


def time_points(doc: ProjectDocument) -> list[list[tuple[int, int]]]:
    """Of each clip of Main: when it shows which moment of its source."""
    return [
        [(p.at_ms, p.source_ms) for p in (c.retime.points if c.retime else None) or []]
        for c in doc.main_track.clips
    ]


def check_backwards(doc: ProjectDocument, applied: int) -> str | None:
    """Case 27: the second clip runs from its end to its start, and nothing else changed."""
    if segments(doc) != ORIGINAL:
        return f"video {segments(doc)}"
    points = time_points(doc)
    return None if points == [[], [(0, 20000), (20000, 0)], []] else f"points {points}"


def check_frozen_end(doc: ProjectDocument, applied: int) -> str | None:
    """Case 28: the video is 2 s longer, and shows its last picture all that time."""
    if segments(doc)[:2] != ORIGINAL[:2] or doc.duration_ms != 47000:
        return f"video {segments(doc)}, {doc.duration_ms} ms"
    points = time_points(doc)[-1]
    if len(points) < 2:
        return "nothing stands still"
    (start, shown), (end, shown_last) = points[-2:]
    still = end - start == 2000 and shown == shown_last and 9900 <= shown <= 10000
    return None if still else f"points {points}"


def check_b_roll(doc: ProjectDocument, applied: int) -> str | None:
    frame = doc.min_duration_ms
    placed = any(
        track.muted
        and clip.asset_id == BROLL.id
        and abs(clip.timeline_start_ms - 5000) <= frame
        and abs(clip.timeline_end_ms - 10000) <= frame
        for track in doc.video_tracks[1:]
        for clip in track.clips
    )
    return (
        None
        if placed and segments(doc) == ORIGINAL
        else "expected muted upper B-roll and unchanged Main"
    )


def check_music(doc: ProjectDocument, applied: int) -> str | None:
    placed = any(
        not track.sync_lock
        and clip.asset_id == MUSIC.id
        and clip.timeline_start_ms == 0
        and clip.duration_ms == MUSIC.duration_ms
        for track in doc.audio_tracks
        for clip in track.clips
    )
    return None if placed else "expected a full music bed at zero on a non-sync-locked track"


def check_vignette_and_grain(doc: ProjectDocument, applied: int) -> str | None:
    if segments(doc) != ORIGINAL:
        return "video changed"
    types = [sorted(effect.type for effect in clip.effects or []) for clip in doc.main_track.clips]
    return None if types == [["grain", "vignette"]] * 3 else f"effects {types}"


def effect_at(doc: ProjectDocument, at_ms: int, kind: str) -> bool:
    """Whether an effect of this type can be seen on the main track. At normal speed."""
    for clip in doc.main_track.clips:
        if not clip.timeline_start_ms <= at_ms < clip.timeline_end_ms:
            continue
        for effect in clip.effects or []:
            if effect.type != kind or effect.enabled is False:
                continue
            if effect.amount_keyframes:
                animation = Animation(property="amount", keyframes=effect.amount_keyframes)
                if animation.value_at(clip.source_in_ms + at_ms - clip.timeline_start_ms) > 0:
                    return True
            elif effect.amount_percent != 0:  # an absent amount is the usual one
                return True
    return False


def blurred_between(start_ms: int, end_ms: int) -> Callable[[ProjectDocument, int], str | None]:
    """Cases 15 and 27: the blur is there in this range and nowhere else, with cuts or with
    keyframes. Up to 200 ms around its edges don't matter, for a soft beginning."""

    def check(doc: ProjectDocument, applied: int) -> str | None:
        if doc.main_track.clips[-1].timeline_end_ms != 45000:
            return "the video has another length"
        for at_ms in range(0, 45000, 100):
            if min(abs(at_ms - start_ms), abs(at_ms - end_ms)) <= 200:
                continue
            if effect_at(doc, at_ms, "blur") != (start_ms <= at_ms < end_ms):
                return f"wrong at {at_ms} ms"
        return None

    return check


def check_blurred_faces(doc: ProjectDocument, applied: int) -> str | None:
    """Case 16: every clip has the effect of blur_faces, and nothing else."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    for clip in doc.main_track.clips:
        effects = clip.effects or []
        if len(effects) != 1 or effects[0].mask is None or effects[0].mask.searched is None:
            return f"{clip.id} has {[effect.type for effect in effects]}"
    return None


def check_follows_speaker(doc: ProjectDocument, applied: int) -> str | None:
    """The face at 0.7 of a wide picture is in the middle of a vertical one."""
    if (wrong := check_vertical(doc, applied)) is not None:
        return wrong
    places = [clip.x_percent for clip in doc.main_track.clips]
    return None if all(x == -63 for x in places) else f"x_percent {places}"


def check_flip(doc: ProjectDocument, applied: int) -> str | None:
    """Case 17: only the second clip is flipped, and the effect "mirror" isn't used."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    clips = doc.main_track.clips
    if any(clip.effects for clip in clips):
        return "an effect was added"
    if any(clip.flip_y for clip in clips):
        return "a clip is upside down"
    flips = [bool(clip.flip_x) for clip in clips]
    return None if flips == [False, True, False] else f"flips {flips}"


def _captions(doc: ProjectDocument) -> list[TextItem] | None:
    tracks = [track for track in doc.overlay_tracks if track.captions]
    return tracks[0].items if len(tracks) == 1 else None


def _too_many_words(captions: list[TextItem], most: int) -> str | None:
    longest = max(captions, key=lambda item: len(item.text.split()))
    return f"{longest.text!r} is too long" if len(longest.text.split()) > most else None


def check_speech_captions(doc: ProjectDocument, applied: int) -> str | None:
    """Case 20: everything that is said, in order, at most four words at a time."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    captions = _captions(doc)
    if not captions:
        return "no captions"
    if " ".join(item.text for item in captions).split() != " ".join(SPOKEN.values()).split():
        return f"wrong words: {[item.text for item in captions]}"
    return _too_many_words(captions, 4)


def check_cut_and_captions(doc: ProjectDocument, applied: int) -> str | None:
    """Case 21: every caption lies over speech of the video that was cut."""
    if doc.duration_ms >= 45000 - 5000:
        return "the silences weren't cut"
    captions = _captions(doc)
    if not captions:
        return "no captions"
    speech = []
    for clip in doc.main_track.clips:
        by = clip.timeline_start_ms - clip.source_in_ms
        transcript = SPEECH.indexes[clip.asset_id].transcript
        assert transcript is not None
        for sentence in transcript.sentences:
            start = max(sentence.start_ms, clip.source_in_ms)
            end = min(sentence.end_ms, clip.source_out_ms)
            if start < end:
                speech.append((start + by - 400, end + by + 400))
    for item in captions:
        if not any(
            start <= item.timeline_start_ms and item.timeline_end_ms <= last
            for start, last in speech
        ):
            return f"{item.text!r} isn't over speech"
    return _too_many_words(captions, 3)


def check_yellow_title(doc: ProjectDocument, applied: int) -> str | None:
    """Case 22: only the look of the title changed."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    if texts(doc) != [("intro", 0, 3000)]:
        return f"texts {texts(doc)}"
    style = doc.overlay_tracks[-1].items[0].style
    red, green, blue = (int(style.color[i : i + 2], 16) for i in (1, 3, 5))
    if red <= 200 or green <= 200 or blue >= 100:
        return f"colour {style.color}"
    return None if (style.outline_percent or 0) > 0 else "no outline"


def check_logo(doc: ProjectDocument, applied: int) -> str | None:
    """Case 23: small, at the top right, and there all the time."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    clips = [clip for track in doc.video_tracks[1:] for clip in track.clips]
    if [clip.asset_id for clip in clips] != [LOGO.id]:
        return "expected one clip of the logo above Main"
    logo = clips[0]
    if (logo.timeline_start_ms, logo.timeline_end_ms) != (0, 45000):
        return f"the logo is there from {logo.timeline_start_ms} to {logo.timeline_end_ms}"
    place = (logo.scale_percent or 100, logo.x_percent or 0, logo.y_percent or 0)
    # From 50 on, its middle is outside the picture.
    seen = place[0] <= 30 and 20 < place[1] < 50 and -50 < place[2] < -20
    return None if seen else f"place {place}"


def check_progress_bar(doc: ProjectDocument, applied: int) -> str | None:
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    shapes = [shape for track in doc.overlay_tracks for shape in track.shapes or []]
    if [shape.shape for shape in shapes] != ["rectangle"]:
        return f"shapes {[shape.shape for shape in shapes]}"
    bar = shapes[0]
    if (bar.timeline_start_ms, bar.timeline_end_ms) != (0, 45000):
        return f"the bar is there from {bar.timeline_start_ms} to {bar.timeline_end_ms}"
    color = bar.style.color or "#FFFFFF"
    red, green, blue = (int(color[i : i + 2], 16) for i in (1, 3, 5))
    if red <= 180 or green >= 100 or blue >= 100:
        return f"colour {color}"
    if bar.style.reveal != "right" or (bar.style.y_percent or 0) <= 40:
        return f"reveal {bar.style.reveal}, y {bar.style.y_percent}"
    return None


def check_slideshow(doc: ProjectDocument, applied: int) -> str | None:
    clips = doc.main_track.clips
    if sorted(clip.asset_id for clip in clips) != [photo.id for photo in PHOTOS]:
        return f"clips of {[clip.asset_id for clip in clips]}"
    times = [(clip.timeline_start_ms, clip.timeline_end_ms) for clip in clips]
    expected = [(i * 3000, (i + 1) * 3000) for i in range(4)]
    return None if times == expected else f"times {times}"


def check_vertical(doc: ProjectDocument, applied: int) -> str | None:
    """Cases 26 and 27: 9:16, and every clip fills the picture."""
    size = (doc.settings.width, doc.settings.height)
    if size != (1080, 1920):
        return f"size {size}"
    if segments(doc) != ORIGINAL:
        return "the cuts were changed"
    for clip in doc.main_track.clips:
        if clip.fit != "cover" and (clip.scale_percent or 100) < 316:
            return f"{clip.id} doesn't fill the picture: scale {clip.scale_percent}"
    return None


def check_equally_loud(doc: ProjectDocument, applied: int) -> str | None:
    """Case 28: the estimates of the clips are within 1 LU."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    if any(clip.muted or clip.volume_percent == 0 for clip in doc.main_track.clips):
        return "a clip is silent"
    loud = [
        CLIP_LUFS[clip.asset_id] + 20 * math.log10((clip.volume_percent or 100) / 100)
        for clip in doc.main_track.clips
    ]
    return None if max(loud) - min(loud) <= 1 else f"loudness {[round(lufs, 1) for lufs in loud]}"


def check_ducked_music(doc: ProjectDocument, applied: int) -> str | None:
    """Case 29: the music's track ducks, and no volume is animated."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    clips = [clip for track in doc.clip_tracks for clip in track.clips]
    if any(animated(clip, "volume_percent") for clip in clips):
        return "the volume has keyframes"
    ducked = {track.id: track.duck_percent for track in doc.clip_tracks if track.duck_percent}
    good = list(ducked) == ["music"] and 40 <= (ducked.get(TrackId("music")) or 0) <= 90
    return None if good else f"ducked {ducked}"


def check_less_noise(doc: ProjectDocument, applied: int) -> str | None:
    """Case 30: noise goes from every clip, and nothing is cut."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    for clip in doc.main_track.clips:
        effects = [e for e in clip.sound_effects or [] if e.enabled is not False]
        if not any(e.type == "reduce_noise" and e.amount_percent != 0 for e in effects):
            return f"{clip.id} has {[effect.type for effect in effects]}"
    return None


def _processing(doc: ProjectDocument) -> list[dict[str, object]]:
    return [
        clip.processing.model_dump(exclude_none=True) if clip.processing else {}
        for clip in doc.main_track.clips
    ]


def check_stabilised(doc: ProjectDocument, applied: int) -> str | None:
    """Case 31: only the first clip, and nothing but stabilising."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    first, *others = _processing(doc)
    return None if set(first) == {"stabilise_percent"} and not any(others) else f"{first}, {others}"


def check_voice(doc: ProjectDocument, applied: int) -> str | None:
    """Case 32: all clips have speech. Nothing is cut."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    got = _processing(doc)
    return None if all(set(p) == {"isolate_voice_percent"} for p in got) else f"{got}"


def check_green_screen(doc: ProjectDocument, applied: int) -> str | None:
    """The green of the second clip is taken out, and a white rectangle lies behind it."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    for clip in doc.main_track.clips:
        keys = [e for e in clip.effects or [] if e.type == "chroma_key" and e.enabled is not False]
        if len(keys) != (clip.id == "c2"):
            return f"{len(keys)} chroma_key effects on {clip.id}"
        if any(key.amount_percent == 0 for key in keys):
            return "the chroma_key does nothing"
        if any(not 100 <= (120 if k.hue_degrees is None else k.hue_degrees) <= 140 for k in keys):
            return f"hue {keys[0].hue_degrees}"
    main = next(i for i, track in enumerate(doc.tracks) if track.id == doc.main_track.id)
    below = [
        shape
        for track in doc.tracks[:main]
        if track.kind == "overlay" and not track.hidden
        for shape in track.shapes or []
    ]
    if [shape.shape for shape in below] != ["rectangle"]:
        return f"shapes below the video: {[shape.shape for shape in below]}"
    shape = below[0]
    if shape.timeline_start_ms > 15000 or shape.timeline_end_ms < 35000:
        return f"background from {shape.timeline_start_ms} to {shape.timeline_end_ms}"
    style = shape.style
    if (style.width_percent or 0) < 100 or (style.height_percent or 0) < 100:
        return f"background of {style.width_percent} x {style.height_percent} percent"
    return None if (style.color or "#FFFFFF").upper() == "#FFFFFF" else f"color {style.color}"


def check_circle(doc: ProjectDocument, applied: int) -> str | None:
    """Of pictures of 1920 x 1080: an ellipse that is as wide as it is high, in pixels."""
    if segments(doc) != ORIGINAL:
        return "the video was changed"
    if [clip.id for clip in doc.main_track.clips if clip.mask] != ["c2"]:
        return "expected a mask on the second clip only"
    mask = doc.main_track.clips[1].mask
    if mask is None or len(mask.areas) != 1 or mask.inverted:
        return f"mask {mask}"
    if mask.areas[0].shape != "ellipse" or mask.areas[0].places[0].height == 0:
        return f"area {mask.areas[0]}"
    place = mask.areas[0].places[0]
    ratio = place.width * 1920 / (place.height * 1080)
    return None if 0.9 <= ratio <= 1.1 else f"{ratio:.2f} times as wide as high"


def _is_person(mask: Mask | None, inverted: bool) -> bool:
    """Exactly this area, and nothing else set."""
    wanted = Mask(areas=[MaskArea(shape="person")], inverted=inverted or None)
    return mask is not None and mask.model_dump() == wanted.model_dump()


def _without_looks(doc: ProjectDocument) -> ProjectDocument:
    doc = doc.model_copy(deep=True)
    for clip in doc.main_track.clips:
        clip.mask = clip.effects = None
    return doc


def check_cut_out(doc: ProjectDocument, applied: int) -> str | None:
    """Case 13: each clip shows only the persons, and nothing else changed."""
    if _without_looks(doc).model_dump() != start_project().document().model_dump():
        return "something else was changed"
    for clip in doc.main_track.clips:
        if not _is_person(clip.mask, inverted=False) or clip.effects:
            return f"{clip.id} has {clip.mask} and {clip.effects}"
    return None


def check_blurred_background(doc: ProjectDocument, applied: int) -> str | None:
    """Case 39: each clip is blurred, but not its persons."""
    if _without_looks(doc).model_dump() != start_project().document().model_dump():
        return "something else was changed"
    for clip in doc.main_track.clips:
        if clip.mask:
            return f"{clip.id} is cut out"
        blurs = [e for e in clip.effects or [] if e.type == "blur" and e.enabled is not False]
        if len(blurs) != 1 or len(clip.effects or []) != 1 or blurs[0].amount_percent == 0:
            return f"{clip.id} has {clip.effects}"
        if not _is_person(blurs[0].mask, inverted=True):
            return f"the blur of {clip.id} has {blurs[0].mask}"
    return None


@dataclass
class Case:
    prompt: str
    check: Callable[[ProjectDocument, int], str | None]
    with_title: bool = False
    extra_media: bool = False
    pictures: list[AssetInfo] = field(default_factory=list)
    empty: bool = False
    """Nothing is on the timeline yet, and only the pictures are in the library."""
    long_first: bool = False
    with_music: bool = False
    """Music lies under the video, on the track `music`."""
    footage: Footage | None = None


CASES = [
    Case(
        "Trim the first 5 seconds off the video",
        video_is([(0, 10000, "a1", 5000), (10000, 30000, "a2", 0), (30000, 40000, "a3", 0)]),
    ),
    Case(
        "Delete the second clip and close the gap",
        video_is([(0, 15000, "a1", 0), (15000, 25000, "a3", 0)]),
    ),
    Case(
        "Split the clip at 0:12",
        video_is([(0, 12000, "a1", 0), (12000, 15000, "a1", 12000), *ORIGINAL[1:]]),
    ),
    Case(
        "Move the last clip to the beginning",
        video_is([(0, 10000, "a3", 0), (10000, 25000, "a1", 0), (25000, 45000, "a2", 0)]),
    ),
    Case("Add a title that says 'Intro' for the first 3 seconds", check_title),
    Case("Change the title text to 'Welcome'", check_retitle, with_title=True),
    Case(
        "Make the whole video 30 seconds long by cutting from the end",
        video_is([(0, 15000, "a1", 0), (15000, 30000, "a2", 0)]),
    ),
    Case(
        "Remove everything between 0:10 and 0:20",
        video_is([(0, 10000, "a1", 0), (10000, 25000, "a2", 5000), (25000, 35000, "a3", 0)]),
    ),
    Case("Add captions 'Part 1' and 'Part 2' at the start of each clip", check_captions),
    Case("Add a crossfade", check_dissolve),
    Case("Put B-roll over 0:05–0:10", check_b_roll, extra_media=True),
    Case("Add music underneath", check_music, extra_media=True),
    Case("Remove the background", check_cut_out),
    Case("Give the whole video a vignette and some film grain", check_vignette_and_grain),
    Case("Blur the last 5 seconds", blurred_between(40000, 45000)),
    Case("Blur the face of the person", check_blurred_faces, footage=FACES),
    Case("Mirror the second clip", check_flip),
    Case(
        "The cut between the first and the second clip comes half a second too early, but keep the "
        "length",
        video_is([(0, 15500, "a1", 0), (15500, 35000, "a2", 500), (35000, 45000, "a3", 0)]),
        long_first=True,
    ),
    Case(
        "Repeat the first clip at the end",
        video_is([*ORIGINAL, (45000, 60000, "a1", 0)]),
    ),
    Case("Add captions", check_speech_captions, footage=SPEECH),
    Case(
        "Cut the silences and add captions with three words at a time",
        check_cut_and_captions,
        footage=SPEECH,
    ),
    Case("Make the title yellow with a black outline", check_yellow_title, with_title=True),
    Case(
        "Put the logo in the top right corner for the whole video",
        check_logo,
        pictures=[LOGO],
    ),
    Case("Add a red progress bar at the bottom", check_progress_bar),
    Case(
        "Make a slideshow of the photos, 3 seconds each",
        check_slideshow,
        pictures=PHOTOS,
        empty=True,
    ),
    Case("Make this a vertical video for TikTok", check_vertical),
    Case("Crop this to 9:16", check_vertical),
    Case(
        "The clips are not equally loud, fix that",
        check_equally_loud,
        footage=UNEVEN_SPEECH,
    ),
    Case(
        "Make the music quieter while someone speaks",
        check_ducked_music,
        with_music=True,
        footage=SPEECH,
    ),
    Case("Remove the background noise", check_less_noise, footage=SPEECH),
    Case("The first clip is shaky, fix that", check_stabilised),
    Case("One can hardly hear the speaker over the wind", check_voice, footage=SPEECH),
    Case("Show the second clip in a circle", check_circle),
    Case("Blur the picture only from second 10 to 12", blurred_between(10000, 12000)),
    Case(
        "The second clip was filmed in front of a green screen. Put a plain white background "
        "behind it",
        check_green_screen,
    ),
    Case("Put a whip pan between all clips", check_whip_pans),
    Case("Play the second clip backwards", check_backwards),
    Case("Freeze the last picture for 2 seconds", check_frozen_end),
    Case(
        "Make this vertical, and keep the speaker in the picture",
        check_follows_speaker,
        footage=FACES,
    ),
    Case("Blur the background", check_blurred_background),
]


PASS_BAR = 0.8
FIRST_RUNS = 2
MOST_RUNS = 5


@dataclass
class Outcome:
    passed: bool
    seconds: float
    note: str = ""


@dataclass
class CaseReport:
    case: Case
    outcomes: list[Outcome] = field(default_factory=list)

    @property
    def passes(self) -> int:
        return sum(outcome.passed for outcome in self.outcomes)

    @property
    def unclear(self) -> bool:
        return 0 < self.passes < len(self.outcomes)

    @property
    def passed(self) -> bool:
        return self.passes >= PASS_BAR * len(self.outcomes)


async def run_once(case: Case, model: str, log: RunLog) -> Outcome:
    builder = project() if case.empty else start_project(case.with_title, case.long_first)
    if case.with_music:
        builder.audio_track("music", name="Music", sync_lock=False)
        builder.clip("m1", asset=MUSIC, src=(s(0), s(45)))
    for picture in case.pictures:
        builder.asset(picture)
    doc, assets = builder.build()
    if case.extra_media:
        assets |= {BROLL.id: BROLL, MUSIC.id: MUSIC}
    name = f"A{CASES.index(case) + 1}"
    started = time.monotonic()
    try:
        result = await run_agent(
            case.prompt,
            doc,
            assets,
            model,
            footage=case.footage,
            max_llm_calls=10,
            timeout_s=180,
        )
    except AgentFailed as err:
        log.save(name, case.prompt, err)
        return Outcome(False, time.monotonic() - started, f"{err.code}: {err.message}")
    log.save(name, case.prompt, result)
    problem = case.check(result.document, len(result.operations))
    note = problem or ""
    if problem:
        note += f" | timeline: {format_timeline(result.document).replace(chr(10), ' / ')}"
    return Outcome(problem is None, time.monotonic() - started, note)


async def evaluate(
    cases: list[Case], model: str, runs: int | None, parallel: int, log: RunLog
) -> list[CaseReport]:
    """Without `runs`, each case runs until its result is clear. Nearly all cases give the same
    result every time, so two that agree are enough."""
    gate = asyncio.Semaphore(parallel)
    reports = [CaseReport(case) for case in cases]

    async def one(report: CaseReport) -> None:
        async with gate:
            outcome = await run_once(report.case, model, log)
        report.outcomes.append(outcome)
        mark = "pass" if outcome.passed else "FAIL"
        print(f"[{mark}] {report.case.prompt} ({outcome.seconds:.0f}s) {outcome.note}", flush=True)

    async def judge(report: CaseReport) -> None:
        await asyncio.gather(*(one(report) for _ in range(runs or FIRST_RUNS)))
        if runs is None and report.unclear:
            await asyncio.gather(*(one(report) for _ in range(MOST_RUNS - FIRST_RUNS)))

    await asyncio.gather(*(judge(report) for report in reports))
    return reports


def write_report(model: str, reports: list[CaseReport], log: RunLog) -> Path:
    today = datetime.date.today().isoformat()
    path = RESULTS_DIR / f"agent-eval-{today}-{model}.md"
    lines = [
        f"# Agent evaluation: {model} ({today})",
        "",
        f"{FIRST_RUNS} runs per case, {MOST_RUNS} if they disagree; then the bar is 4 of 5. "
        f"Overall: **{'PASS' if all(report.passed for report in reports) else 'FAIL'}**.",
        "",
        "| # | Request | Passed | Median time | Failure notes |",
        "|---|---|---|---|---|",
    ]
    for i, report in enumerate(reports, 1):
        times = sorted(o.seconds for o in report.outcomes)
        notes = "; ".join(sorted({o.note.split(" | ")[0] for o in report.outcomes if not o.passed}))
        lines.append(
            f"| {i} | {report.case.prompt} | {report.passes}/{len(times)} | "
            f"{times[len(times) // 2]:.0f} s | {notes.replace('|', '/')} |"
        )
    lines += log.summary()
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", default=get_settings().llm_agent_model)
    parser.add_argument("--cases", help="only these, such as 9,22; writes no report")
    parser.add_argument("--runs", type=int, help="exactly this many per case; writes no report")
    parser.add_argument("--parallel", type=int, default=5)
    args = parser.parse_args()
    numbers = [int(n) for n in args.cases.split(",")] if args.cases else range(1, len(CASES) + 1)
    if unknown := [n for n in numbers if not 1 <= n <= len(CASES)]:
        parser.error(f"no such cases: {unknown}")
    if args.runs is not None and args.runs < 1:
        parser.error("--runs must be at least 1")
    log = RunLog(get_settings().eval_dir)
    cases = [CASES[n - 1] for n in numbers]
    started = time.monotonic()
    reports = asyncio.run(evaluate(cases, args.model, args.runs, args.parallel, log))
    print(f"\n{log.runs} runs in {time.monotonic() - started:.0f} s")
    if args.cases or args.runs:
        for report in reports:
            print(f"{report.passes}/{len(report.outcomes)} {report.case.prompt}")
        return
    path = write_report(args.model, reports, log)
    print(f"report: {path}\n" + path.read_text())


if __name__ == "__main__":
    main()
