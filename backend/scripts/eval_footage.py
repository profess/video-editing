"""Footage evaluation (plan 03 §4.9): the agent edits real footage using the index and frames.

F7 (plan 09) is a two-step Plan-mode case: propose "Cut all the silences", then revise it with
"keep the pause before 'okay so'" and check that pause survives while the others stay cut.

Runs the real analyzers once per fixture (cached in data/eval/<name>.index.json) and the real
agent loop in memory, then checks the resulting document against data/eval/truth.json.
Pass bar: each case succeeds in at least 4 of 5 runs. Never run in CI.

Inside the backend container (FFmpeg, Whisper), with the plans folder mounted for the report:

    docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend \\
        python -m scripts.eval_footage --model gemma4-12b --runs 5
"""

import argparse
import asyncio
import datetime
import json
import os
import time
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from pydantic import BaseModel

from app.agent.llm import NRPClient
from app.agent.loop import AgentFailed, AgentMode, run_agent
from app.agent.perception import PerceptionContext
from app.agent.revise_context import build_revise_prompt
from app.config import get_settings
from app.domain.document import AssetInfo, ProjectDocument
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


async def build_index(name: str, info: AssetInfo, path: Path) -> FootageIndex:
    cache = EVAL_DIR / f"{name}.index.json"
    if cache.exists() and json.loads(cache.read_text()).get("versions") == INDEX_VERSION:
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


async def load_fixture(name: str) -> Fixture:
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
    return Fixture(info, path, await build_index(name, info, path))


async def run_once(
    case: Case, fx: Fixture, truth: Truth, client: NRPClient, vision: bool
) -> Outcome:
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
        result = await run_agent(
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
            result = await run_agent(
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
    model: str, runs: int, parallel: int, vision: bool
) -> tuple[list[Report], dict[str, Any]]:
    truth: Truth = json.loads((EVAL_DIR / "truth.json").read_text())
    fixtures = {name: await load_fixture(name) for name in ("talk", "event")}
    settings = get_settings()
    client = NRPClient(
        settings.nrp_base_url, settings.nrp_api_key, model, settings.llm_request_timeout_s
    )
    gate = asyncio.Semaphore(parallel)
    reports = [Report(case) for case in CASES]

    async def one(report: Report) -> None:
        async with gate:
            outcome = await run_once(
                report.case, fixtures[report.case.fixture], truth, client, vision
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
    }
    return reports, timings


def write_report(
    model: str, runs: int, reports: list[Report], timings: dict[str, Any], vision: bool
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
    args = parser.parse_args()
    reports, timings = asyncio.run(evaluate(args.model, args.runs, args.parallel, args.vision))
    path = write_report(args.model, args.runs, reports, timings, args.vision)
    print(f"\nreport: {path}\n" + path.read_text())


if __name__ == "__main__":
    main()
