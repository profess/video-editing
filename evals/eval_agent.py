"""Agent evaluation: 19 requests on made-up projects, N runs each, against the real model.

Checks the resulting document, not the exact tool calls. Needs no media files. Pass bar: every
case succeeds in at least 4 of 5 runs. From the repo root:

    uv run --project evals python -m evals.eval_agent --model gemma4-12b --runs 5
"""

import argparse
import asyncio
import datetime
import time
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

from evals.desktop_agent import AgentFailed, RunLog, run_agent
from evals.support.document import ProjectDocument
from evals.support.dsl import ProjectBuilder, a, project, s
from evals.support.notation import format_timeline
from evals.support.settings import RESULTS_DIR, get_settings

A1, A2, A3 = a("a1", s(15)), a("a2", s(20)), a("a3", s(10))

BROLL = a("b-roll", s(10))
MUSIC = a("music", s(60), has_video=False)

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


def check_blurred_end(doc: ProjectDocument, applied: int) -> str | None:
    """Case 15: everything from 40 to 45 s is blurred, and nothing before it has effects."""
    clips = doc.main_track.clips
    if clips[-1].timeline_end_ms != 45000:
        return "the video has another length"
    for clip in clips:
        # An absent amount is the usual one.
        blurred = any(
            effect.type == "blur" and effect.amount_percent != 0 and effect.enabled is not False
            for effect in clip.effects or []
        )
        if clip.timeline_start_ms >= 40000 and not blurred:
            return f"no blur at {clip.timeline_start_ms}"
        if clip.timeline_start_ms < 40000 and (clip.effects or clip.timeline_end_ms > 40000):
            return f"wrong effects or cut at {clip.timeline_start_ms}"
    return None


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


@dataclass
class Case:
    prompt: str
    check: Callable[[ProjectDocument, int], str | None]
    with_title: bool = False
    extra_media: bool = False
    long_first: bool = False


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
    Case("Remove the background", check_unsupported),
    Case("Give the whole video a vignette and some film grain", check_vignette_and_grain),
    Case("Blur the last 5 seconds", check_blurred_end),
    Case("Blur the face of the person", check_unsupported),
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
]


@dataclass
class Outcome:
    passed: bool
    seconds: float
    note: str = ""


@dataclass
class CaseReport:
    case: Case
    outcomes: list[Outcome] = field(default_factory=list)


async def run_once(case: Case, model: str, gate: asyncio.Semaphore, log: RunLog) -> Outcome:
    async with gate:
        doc, assets = start_project(case.with_title, case.long_first).build()
        if case.extra_media:
            assets |= {BROLL.id: BROLL, MUSIC.id: MUSIC}
        name = f"A{CASES.index(case) + 1}"
        started = time.monotonic()
        try:
            result = await run_agent(
                case.prompt, doc, assets, model, max_llm_calls=10, timeout_s=180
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


async def evaluate(model: str, runs: int, parallel: int, log: RunLog) -> list[CaseReport]:
    gate = asyncio.Semaphore(parallel)
    reports = [CaseReport(case) for case in CASES]

    async def one(report: CaseReport) -> None:
        report.outcomes.append(await run_once(report.case, model, gate, log))
        last = report.outcomes[-1]
        mark = "pass" if last.passed else "FAIL"
        print(f"[{mark}] {report.case.prompt} ({last.seconds:.0f}s) {last.note}")

    await asyncio.gather(*(one(r) for r in reports for _ in range(runs)))
    return reports


def write_report(model: str, runs: int, reports: list[CaseReport], log: RunLog) -> Path:
    today = datetime.date.today().isoformat()
    path = RESULTS_DIR / f"agent-eval-{today}-{model}.md"
    all_pass = all(sum(o.passed for o in r.outcomes) >= max(1, round(runs * 0.8)) for r in reports)
    lines = [
        f"# Agent evaluation: {model} ({today})",
        "",
        f"{runs} runs per case; pass bar: at least {max(1, round(runs * 0.8))}/{runs}. "
        f"Overall: **{'PASS' if all_pass else 'FAIL'}**.",
        "",
        "| # | Request | Passed | Median time | Failure notes |",
        "|---|---|---|---|---|",
    ]
    for i, report in enumerate(reports, 1):
        passed = sum(o.passed for o in report.outcomes)
        times = sorted(o.seconds for o in report.outcomes)
        notes = "; ".join(sorted({o.note.split(" | ")[0] for o in report.outcomes if not o.passed}))
        lines.append(
            f"| {i} | {report.case.prompt} | {passed}/{runs} | {times[len(times) // 2]:.0f} s | "
            f"{notes.replace('|', '/')} |"
        )
    lines += log.summary()
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", default=get_settings().llm_agent_model)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--parallel", type=int, default=5)
    args = parser.parse_args()
    log = RunLog(get_settings().eval_dir)
    reports = asyncio.run(evaluate(args.model, args.runs, args.parallel, log))
    path = write_report(args.model, args.runs, reports, log)
    print(f"\nreport: {path}\n" + path.read_text())


if __name__ == "__main__":
    main()
