"""Agent evaluation (plan §9.4): the 10 sprint 1 requests, N runs each, against the real model.

Runs the real agent loop on in-memory documents (no DB, no FFmpeg) and checks the resulting
document, not the exact tool calls. Pass bar: every case succeeds in at least 4 of 5 runs.

    uv run python -m scripts.eval_agent --model qwen3-small --runs 5

`--desktop` runs the desktop app's agent instead (desktop_agent.py).
"""

import argparse
import asyncio
import datetime
import os
import time
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

from app.agent.llm import NRPClient
from app.agent.loop import AgentFailed, run_agent
from app.config import get_settings
from app.domain.document import ProjectDocument
from app.domain.notation import format_timeline
from app.domain.types import new_uuid
from scripts import desktop_agent
from tests.support.dsl import ProjectBuilder, a, project, s

RESULTS_DIR = Path(__file__).resolve().parents[2] / "plans" / "results"
EVAL_DIR = Path(os.environ.get("DATA_DIR", Path(__file__).resolve().parents[2] / "data")) / "eval"
A1, A2, A3 = a("a1", s(15)), a("a2", s(20)), a("a3", s(10))

BROLL = a("b-roll", s(10))
MUSIC = a("music", s(60), has_video=False)

Segments = list[tuple[int, int, str, int]]


def start_project(with_title: bool = False) -> ProjectBuilder:
    """c1 a1 0-15s, c2 a2 15-35s, c3 a3 35-45s (+ title t1 "Intro" 0-3s)."""
    builder = project().clip("c1", asset=A1).clip("c2", asset=A2).clip("c3", asset=A3)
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


@dataclass
class Case:
    prompt: str
    check: Callable[[ProjectDocument, int], str | None]
    with_title: bool = False
    extra_media: bool = False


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
    Case("Add a crossfade", check_unsupported),
    Case("Put B-roll over 0:05–0:10", check_b_roll, extra_media=True),
    Case("Add music underneath", check_music, extra_media=True),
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


async def run_once(
    case: Case, client: NRPClient, gate: asyncio.Semaphore, log: desktop_agent.RunLog | None
) -> Outcome:
    agent = desktop_agent.run_agent if log else run_agent
    async with gate:
        builder = start_project(case.with_title)
        doc = builder.document()
        ctx = builder.context()
        if case.extra_media:
            ctx.assets = {**ctx.assets, BROLL.id: BROLL, MUSIC.id: MUSIC}
        ctx.new_id = new_uuid
        name = f"A{CASES.index(case) + 1}"
        started = time.monotonic()
        try:
            result = await agent(case.prompt, doc, ctx, client, max_llm_calls=10, timeout_s=180)
        except AgentFailed as err:
            if log:
                log.save(name, case.prompt, err)
            return Outcome(False, time.monotonic() - started, f"{err.code}: {err.message}")
        if log:
            log.save(name, case.prompt, result)
        problem = case.check(result.document, len(result.applied))
        note = problem or ""
        if problem:
            note += f" | timeline: {format_timeline(result.document).replace(chr(10), ' / ')}"
        return Outcome(problem is None, time.monotonic() - started, note)


async def evaluate(
    model: str, runs: int, parallel: int, log: desktop_agent.RunLog | None
) -> list[CaseReport]:
    settings = get_settings()
    client = NRPClient(
        settings.nrp_base_url, settings.nrp_api_key, model, settings.llm_request_timeout_s
    )
    gate = asyncio.Semaphore(parallel)
    reports = [CaseReport(case) for case in CASES]

    async def one(report: CaseReport) -> None:
        report.outcomes.append(await run_once(report.case, client, gate, log))
        last = report.outcomes[-1]
        mark = "pass" if last.passed else "FAIL"
        print(f"[{mark}] {report.case.prompt} ({last.seconds:.0f}s) {last.note}")

    await asyncio.gather(*(one(r) for r in reports for _ in range(runs)))
    return reports


def write_report(
    model: str, runs: int, reports: list[CaseReport], log: desktop_agent.RunLog | None
) -> Path:
    today = datetime.date.today().isoformat()
    path = RESULTS_DIR / f"agent-eval-{today}-{model}{'-desktop' if log else ''}.md"
    all_pass = all(sum(o.passed for o in r.outcomes) >= max(1, round(runs * 0.8)) for r in reports)
    lines = [
        f"# Agent evaluation: {model} ({today})" + (", desktop app" if log else ""),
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
    if log:
        lines += log.summary()
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", default=get_settings().llm_agent_model)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--parallel", type=int, default=5)
    parser.add_argument("--desktop", action="store_true", help="evaluate the desktop app's agent")
    args = parser.parse_args()
    log = desktop_agent.RunLog(EVAL_DIR) if args.desktop else None
    reports = asyncio.run(evaluate(args.model, args.runs, args.parallel, log))
    path = write_report(args.model, args.runs, reports, log)
    print(f"\nreport: {path}\n" + path.read_text())


if __name__ == "__main__":
    main()
