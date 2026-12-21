"""Footage evaluation (plan 03 §4.9): the agent edits real footage using the index and frames.

F7 (plan 09) is a two-step Plan-mode case: propose "Cut all the silences", then revise it with
"keep the pause before 'okay so'" and check that pause survives while the others stay cut.

Runs the real analyzers once per fixture (cached in data/eval/<name>.index.json) and the real
agent loop in memory, then checks the resulting document against data/eval/truth.json.
Pass bar: each case succeeds in at least 4 of 5 runs. Never run in CI.

`--demo` (plan 11 §4.2) runs only the demo chain instead: C1 (Plan mode) cleanup, C2 B-roll
over the phrase, C3 title, each on the previous step's result, at 1920x1080@60 with vision off;
writes `plans/results/demo-eval-<date>-<model>.md`. Bar: at least ceil(0.8 x N) full chains.

`--desktop` evaluates the desktop app's analyzers and agent instead (desktop_agent.py), with the
index cached in data/eval/<name>.desktop-index.json. That runs on the host, not in the container.

Inside the backend container (FFmpeg, Whisper), with the plans folder mounted for the report:

    docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend \\
        python -m scripts.eval_footage --model gemma4-12b --runs 5
"""

import argparse
import asyncio
import datetime
import json
import math
import os
import statistics
import time
from collections.abc import Callable
from dataclasses import dataclass, field, replace
from pathlib import Path
from typing import Any

from pydantic import BaseModel

from app.agent.llm import NRPClient
from app.agent.loop import AgentFailed, AgentMode, run_agent
from app.agent.perception import PerceptionContext
from app.agent.revise_context import build_revise_prompt
from app.config import get_settings
from app.domain.document import AssetInfo, MediaClip, ProjectDocument
from app.domain.footage import (
    CaptionsData,
    FootageIndex,
    LayerName,
    LayerStatus,
    ShotsData,
    SilencesData,
    TranscriptData,
)
from app.domain.notation import format_timeline
from app.domain.types import AssetId, Ms, new_uuid
from app.media.analysis import captions, shots, silences, transcript
from app.media.analysis.base import AnalysisAsset
from app.media.frames import FRAME_WIDTH, FrameUnavailable, grab_frame
from app.media.probe import probe
from scripts import desktop_agent
from tests.support.dsl import project

EVAL_DIR = Path(os.environ.get("DATA_DIR", Path(__file__).resolve().parents[2] / "data")) / "eval"
RESULTS_DIR = Path(__file__).resolve().parents[2] / "plans" / "results"
INDEX_VERSION = {
    "silences": silences.VERSION,
    "transcript": transcript.VERSION,
    "shots": shots.VERSION,
    "captions": captions.VERSION,
}

Truth = dict[str, Any]


# --- the index, built with the real analyzers ---


async def build_index(name: str, info: AssetInfo, path: Path, desktop: bool) -> FootageIndex:
    cache = EVAL_DIR / f"{name}.{'desktop-' if desktop else ''}index.json"
    if desktop:  # delete the cache to build it again
        if not cache.exists():
            built = await desktop_agent.build_layers(path)
            cache.write_text(json.dumps({"layers": built}, indent=1))
        stored = json.loads(cache.read_text())
    elif cache.exists() and json.loads(cache.read_text()).get("versions") == INDEX_VERSION:
        stored = json.loads(cache.read_text())
    else:
        settings = get_settings()
        vision = NRPClient(
            settings.nrp_base_url,
            settings.nrp_api_key,
            settings.llm_vision_model,
            settings.llm_request_timeout_s,
        )
        whisper = transcript.WhisperTranscriber(
            settings.whisper_model,
            settings.whisper_compute_type,
            settings.whisper_cpu_threads,
            settings.whisper_model_dir,
        )
        asset = AnalysisAsset(info.id, path, info.duration_ms, info.has_audio)
        layers: dict[str, Any] = {}
        timings: dict[str, float] = {}
        for layer, run in [
            ("silences", lambda: silences.detect_silences("ffmpeg", asset)),
            ("transcript", lambda: transcript.transcribe_asset("ffmpeg", whisper, asset)),
            ("shots", lambda: shots.detect_shots("ffmpeg", asset)),
        ]:
            started = time.monotonic()
            outcome = await run()
            timings[layer] = time.monotonic() - started
            layers[layer] = outcome.data.model_dump() if outcome.data else None
        started = time.monotonic()
        shot_list = ShotsData.model_validate(layers["shots"]).items
        outcome = await captions.caption_shots("ffmpeg", vision, asset, shot_list, 4, 200)
        timings["captions"] = time.monotonic() - started
        layers["captions"] = outcome.data.model_dump() if outcome.data else None
        stored = {"versions": INDEX_VERSION, "layers": layers, "seconds": timings}
        cache.write_text(json.dumps(stored, indent=1))
        print(f"indexed {name}: " + ", ".join(f"{k} {v:.1f}s" for k, v in timings.items()))

    layers = stored["layers"]

    def data(layer: str, model: type[BaseModel]) -> Any:
        return model.model_validate(layers[layer]) if layers.get(layer) else None

    shot_data: ShotsData = data("shots", ShotsData)
    caption_data: CaptionsData | None = data("captions", CaptionsData)
    texts = caption_data.captions if caption_data else [None] * len(shot_data.items)
    status: dict[LayerName, LayerStatus] = {
        name: "ready" if layers.get(name) else "skipped"
        for name in INDEX_VERSION  # type: ignore[misc]
    }
    return FootageIndex(
        asset_id=info.id,
        filename=f"{name}.mp4",
        silences=data("silences", SilencesData),
        transcript=data("transcript", TranscriptData),
        shots=[
            s.model_copy(update={"caption": c}) for s, c in zip(shot_data.items, texts, strict=True)
        ],
        status=status,
    )


class LocalFrames:
    """FrameSource over local fixture files."""

    def __init__(self, paths: dict[AssetId, Path]) -> None:
        self.paths = paths

    async def frame(self, asset_id: AssetId, source_ms: Ms, width: int = FRAME_WIDTH) -> bytes:
        path = self.paths.get(asset_id)
        if path is None:
            raise FrameUnavailable(f"unknown asset {asset_id}")
        return await grab_frame("ffmpeg", path, source_ms, width)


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


async def load_fixture(name: str, desktop: bool) -> Fixture:
    path = EVAL_DIR / f"{name}.mp4"
    facts = await probe(path)
    info = AssetInfo(
        id=AssetId(name),
        duration_ms=Ms(facts.duration_ms),
        width=facts.width,
        height=facts.height,
        fps_num=facts.fps_num,
        fps_den=facts.fps_den,
        has_audio=facts.has_audio,
        original_filename=f"{name}.mp4",
    )
    return Fixture(info, path, await build_index(name, info, path, desktop))


async def run_once(
    case: Case, fx: Fixture, truth: Truth, client: NRPClient, vision: bool, desktop: bool
) -> Outcome:
    agent = desktop_agent.run_agent if desktop else run_agent
    builder = project(width=1280, height=720, fps=30).clip(f"{case.fixture}1", asset=fx.info)
    doc, ctx = builder.build()
    ctx.new_id = new_uuid
    perception = PerceptionContext(
        indexes={fx.info.id: fx.index},
        frames=LocalFrames({fx.info.id: fx.path}) if vision else None,
        view_calls_left=get_settings().agent_max_view_calls if vision else 0,
    )
    started = time.monotonic()
    mode: AgentMode = "propose" if case.revise else "apply"
    looks = 0
    try:
        result = await agent(
            case.prompt,
            doc,
            ctx,
            client,
            perception=perception,
            max_llm_calls=16,
            timeout_s=300,
            mode=mode,
        )
        looks += len(result.looked_at)
        problem = case.check(result.document, truth)
        if problem is None and case.revise and case.revise_check:
            # F7: revise the proposal on the same base document, as a Revise job would.
            prompt = build_revise_prompt(
                case.prompt,
                [case.revise],
                result.reply,
                [a.to_dict() for a in result.applied],
                stale=False,
            )
            result = await agent(
                prompt,
                doc,
                ctx,
                client,
                perception=perception,
                max_llm_calls=16,
                timeout_s=300,
                mode="propose",
            )
            looks += len(result.looked_at)
            problem = case.revise_check(result.document, truth)
            if problem:
                problem = f"revision: {problem}"
    except AgentFailed as err:
        looks += len(err.details.get("looked_at", []))
        return Outcome(False, time.monotonic() - started, looks, f"{err.code}: {err.message}")
    note = problem or ""
    if problem:
        note += f" | timeline: {format_timeline(result.document).replace(chr(10), ' / ')}"
    return Outcome(problem is None, time.monotonic() - started, looks, note)


NEEDS_VISION = {"F4", "F5"}
"""Cases that need frames or exact visual timing: reported but not gated without vision."""


async def evaluate(
    model: str, runs: int, parallel: int, vision: bool, desktop: bool
) -> tuple[list[Report], dict[str, Any]]:
    truth: Truth = json.loads((EVAL_DIR / "truth.json").read_text())
    fixtures = {name: await load_fixture(name, desktop) for name in ("talk", "event")}
    settings = get_settings()
    client = NRPClient(
        settings.nrp_base_url, settings.nrp_api_key, model, settings.llm_request_timeout_s
    )
    gate = asyncio.Semaphore(parallel)
    reports = [Report(case) for case in CASES]

    async def one(report: Report) -> None:
        async with gate:
            outcome = await run_once(
                report.case, fixtures[report.case.fixture], truth, client, vision, desktop
            )
        report.outcomes.append(outcome)
        mark = "pass" if outcome.passed else "FAIL"
        print(
            f"[{mark}] {report.case.id} {report.case.prompt} ({outcome.seconds:.0f}s, "
            f"{outcome.looks} looks) {outcome.note}",
            flush=True,
        )

    await asyncio.gather(*(one(r) for r in reports for _ in range(runs)))
    timings = {
        name: json.loads((EVAL_DIR / f"{name}.index.json").read_text()).get("seconds", {})
        for name in fixtures
        if not desktop
    }
    return reports, timings


def write_report(
    model: str,
    runs: int,
    reports: list[Report],
    timings: dict[str, Any],
    vision: bool,
    desktop: bool,
) -> Path:
    today = datetime.date.today().isoformat()
    suffix = ("" if vision else "-novision") + ("-desktop" if desktop else "")
    path = RESULTS_DIR / f"footage-eval-{today}-{model}{suffix}.md"
    bar = max(1, round(runs * 0.8))

    def gated(report: Report) -> bool:
        return vision or report.case.id not in NEEDS_VISION

    all_pass = all(sum(o.passed for o in r.outcomes) >= bar for r in reports if gated(r))
    title = f"# Footage evaluation: {model} ({today})" + ("" if vision else " (no vision)")
    title += ", desktop app" if desktop else ""
    lines = [
        title,
        "",
        "Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and "
        "`event.mp4` (four generated shots; a white square falls at 12.0 s), from "
        "`scripts/make_eval_fixtures.py`. Index built with the real analyzers "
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
    lines += ["", "Indexing time per layer (seconds, CPU in the backend container):", ""]
    for name, layers in timings.items():
        lines.append(f"- `{name}.mp4`: " + ", ".join(f"{k} {v:.1f}" for k, v in layers.items()))
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


# --- the demo chain (plan 11 §4.2) ---

BROLL = AssetId("broll")


async def load_broll(desktop: bool) -> Fixture:
    """`broll.mp4` is a byte copy of `event.mp4` (made by `make_eval_fixtures assemble`), so it
    reuses event's cached index under the B-roll's own id and filename."""
    event = await load_fixture("event", desktop)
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
    talk: Fixture, broll: Fixture, truth: Truth, client: NRPClient, desktop: bool
) -> ChainRun:
    agent = desktop_agent.run_agent if desktop else run_agent
    doc, ctx = (
        project(width=1920, height=1080, fps=60)
        .clip("talk1", asset=talk.info)
        .asset(broll.info)
        .build()
    )
    ctx.new_id = new_uuid
    perception = PerceptionContext(indexes={talk.info.id: talk.index, BROLL: broll.index})
    run = ChainRun()
    for step in CHAIN:
        started = time.monotonic()
        try:
            result = await agent(
                step.prompt,
                doc,
                ctx,
                client,
                perception=perception,
                max_llm_calls=16,
                timeout_s=300,
                mode=step.mode,
            )
        except AgentFailed as err:
            run.steps.append(
                Outcome(False, time.monotonic() - started, 0, f"{err.code}: {err.message}")
            )
            return run
        seconds = time.monotonic() - started
        problem = step.check(result.document, doc, truth)
        if problem:
            timeline = format_timeline(result.document).replace(chr(10), " / ")
            run.steps.append(Outcome(False, seconds, 0, f"{problem} | timeline: {timeline}"))
            return run
        run.steps.append(Outcome(True, seconds, 0))
        doc = result.document
    return run


async def evaluate_demo(model: str, runs: int, parallel: int, desktop: bool) -> list[ChainRun]:
    truth: Truth = json.loads((EVAL_DIR / "truth.json").read_text())
    talk, broll = await load_fixture("talk", desktop), await load_broll(desktop)
    settings = get_settings()
    client = NRPClient(
        settings.nrp_base_url, settings.nrp_api_key, model, settings.llm_request_timeout_s
    )
    gate = asyncio.Semaphore(parallel)
    results: list[ChainRun] = []

    async def one() -> None:
        async with gate:
            run = await run_chain(talk, broll, truth, client, desktop)
        results.append(run)
        marks = " ".join(
            f"{step.id}:{'pass' if o.passed else 'FAIL'}({o.seconds:.0f}s)"
            for step, o in zip(CHAIN, run.steps, strict=False)
        )
        failed = next((o.note for o in run.steps if not o.passed), "")
        print(f"[{'pass' if run.passed else 'FAIL'}] chain {marks} {failed}", flush=True)

    await asyncio.gather(*(one() for _ in range(runs)))
    return results


def write_demo_report(model: str, runs: int, results: list[ChainRun], desktop: bool) -> Path:
    today = datetime.date.today().isoformat()
    path = RESULTS_DIR / f"demo-eval-{today}-{model}{'-desktop' if desktop else ''}.md"
    bar = math.ceil(0.8 * runs)
    full = sum(r.passed for r in results)
    lines = [
        f"# Demo-chain evaluation: {model} ({today})" + (", desktop app" if desktop else ""),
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
    parser.add_argument(
        "--desktop", action="store_true", help="evaluate the desktop app's analyzers and agent"
    )
    args = parser.parse_args()
    if args.demo:
        chains = asyncio.run(evaluate_demo(args.model, args.runs, args.parallel, args.desktop))
        path = write_demo_report(args.model, args.runs, chains, args.desktop)
        print(f"\nreport: {path}\n" + path.read_text())
        return
    reports, timings = asyncio.run(
        evaluate(args.model, args.runs, args.parallel, args.vision, args.desktop)
    )
    path = write_report(args.model, args.runs, reports, timings, args.vision, args.desktop)
    print(f"\nreport: {path}\n" + path.read_text())


if __name__ == "__main__":
    main()
