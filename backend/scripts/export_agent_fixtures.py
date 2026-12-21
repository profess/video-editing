"""Export what this backend's agent does as test fixtures for the desktop app (plans/12 D10 step 4).

The desktop app reimplements the agent in C++; this backend is the reference. Writes three files:

- `agent_tools.json`: the tool definitions sent to a model with vision;
- `agent_views.json`: the footage of a timeline, its log, and one perception tool call, per case;
- `agent_runs.json`: whole agent runs with a scripted model: every request, and the outcome.

    python -m scripts.export_agent_fixtures ../desktop/tests/fixtures  # the committed files
    python -m scripts.export_agent_fixtures /tmp/x --random 5000 --seed 7  # only random views
"""

import argparse
import asyncio
import json
import random
from dataclasses import asdict
from pathlib import Path
from typing import Any

from app.agent.footage_log import format_footage_log
from app.agent.llm import FakeLLMClient, LLMError, LLMResponse, ToolCall
from app.agent.loop import AgentFailed, run_agent
from app.agent.perception import PerceptionContext, run_perception_tool
from app.agent.revise_context import build_revise_prompt
from app.agent.tools import tool_definitions
from app.domain.document import ProjectDocument
from app.domain.footage import FootageIndex, map_to_timeline
from app.domain.types import AssetId
from app.operations import EditContext, OperationError
from scripts.desktop_agent import layers_json
from tests.support.dsl import IndexBuilder, ProjectBuilder, a, index, indexes, project, s
from tests.support.fakes import FakeFrames

Json = dict[str, Any]


def footage_json(footage: dict[AssetId, FootageIndex]) -> Json:
    return {
        key: {"filename": index.filename, "layers": layers_json(index)}
        for key, index in footage.items()
    }


def world(doc: ProjectDocument, ctx: EditContext, footage: dict[AssetId, FootageIndex]) -> Json:
    return {
        "document": doc.model_dump(mode="json"),
        "assets": {key: asdict(asset) for key, asset in ctx.assets.items()},
        "footage": footage_json(footage),
    }


# --- timelines, their footage, and perception calls ---


async def view_case(
    name: str,
    builder: ProjectBuilder,
    footage: dict[AssetId, FootageIndex],
    tool: str,
    arguments: Json,
    *,
    unavailable: set[tuple[str, int]] | None = None,
    calls_left: int = 2,
    budget: int = 12_000,
) -> Json:
    doc, ctx = builder.build()
    frames = FakeFrames(unavailable=unavailable or set())
    context = PerceptionContext(footage, frames, calls_left)
    case: Json = {
        "name": name,
        **world(doc, ctx, footage),
        "budget": budget,
        "log": format_footage_log(map_to_timeline(doc, footage), budget),
        "tool": tool,
        "arguments": arguments,
        "unavailable": sorted(map(list, frames.unavailable)),
        "calls_left": calls_left,
    }
    try:
        seen = await run_perception_tool(doc, tool, arguments, context)
    except OperationError as err:
        return {**case, "error": {"rule": err.rule, "field": err.field}}
    return {
        **case,
        # Python's exact text: this is what the model reads.
        "result": json.dumps(seen.data),
        "images": [[label, jpeg.decode()] for label, jpeg in seen.images],
    }


A1, A2 = a("a1", s(20)), a("a2", s(10))


async def chosen_views() -> list[Json]:
    talk = project().clip("c1", asset=A1, src=(s(10), s(20))).clip("c2", asset=A1, src=(0, s(10)))
    said = (
        index("a1")
        .said(s(1), s(3), "okay so this is")
        .said(s(11), s(13), "um the second part")
        .said(s(15), s(16), "Okay, SO…")
    )
    unusual = index("a1").said(0, s(8), "Umm, Ça va? Don't 'quote' Ünï_9 Mm-hmm hmm. 'uh'")
    many = index("a1")
    for i in range(501):
        many.said(i * 20, i * 20 + 9, "um").silence(i * 20 + 10, i * 20 + 19)
    shots = index("a1").shot(0, s(5), "a “desk” — café").shot(s(5), s(20))
    gap = project().clip("c1", asset=A1, src=(s(10), s(14))).gap(s(2)).clip("c2", asset=A2)
    layered = (
        project()
        .clip("c1", asset=A1)
        .audio_track("sound")
        .clip("m1", asset=A1, src=(s(5), s(20)))
        .text("t1", "Hi", at=0, dur=s(1))
    )
    both = indexes(said.silence(s(5), s(6)).shot(0, s(20), "x"))
    everything: Json = {"start_ms": 0, "end_ms": s(20)}
    tools = ("get_transcript", "find_in_transcript", "get_silences", "find_fillers", "view_frames")

    cases = [
        await view_case(
            "words", talk, indexes(said), "get_transcript", {**everything, "end_ms": s(3)}
        ),
        await view_case("phrase", talk, indexes(said), "find_in_transcript", {"query": "okay, so"}),
        await view_case("no tokens in query", talk, both, "find_in_transcript", {"query": " ?! "}),
        await view_case("fillers, any spelling", talk, indexes(unusual), "find_fillers", {}),
        await view_case(
            "accents", talk, indexes(unusual), "find_in_transcript", {"query": "ça VA"}
        ),
        await view_case(
            "apostrophe", talk, indexes(unusual), "find_in_transcript", {"query": "don't"}
        ),
        await view_case("too many silences", talk, indexes(many), "get_silences", {"min_ms": "5"}),
        await view_case("too many fillers", talk, indexes(many), "find_fillers", {}),
        await view_case(
            "too many matches", talk, indexes(many), "find_in_transcript", {"query": "um"}
        ),
        await view_case("shots only", talk, indexes(shots), "get_transcript", everything),
        await view_case("not indexed", talk, {}, "get_silences", {}),
        await view_case(
            "gap", gap, {}, "view_frames", {"start_ms": 0, "end_ms": s(16), "count": 5}
        ),
        await view_case(
            "last frame missing",
            project().clip("c1", asset=A2),
            {},
            "view_frames",
            {"start_ms": s(10), "end_ms": s(10)},
            unavailable={("a2", 9999)},
        ),
        await view_case(
            "no frame at all",
            project().clip("c1", asset=A2),
            {},
            "view_frames",
            {"start_ms": 0, "end_ms": 10, "count": 1},
            unavailable={("a2", 0)},
        ),
        await view_case("no calls left", gap, {}, "view_frames", everything, calls_left=0),
        await view_case("past the end", gap, {}, "view_frames", {"start_ms": 0, "end_ms": s(99)}),
        await view_case("too many frames", gap, {}, "view_frames", {**everything, "count": 9}),
        await view_case("reversed frames", gap, {}, "view_frames", {"start_ms": 5, "end_ms": 0}),
        await view_case(
            "frames of sound", layered, both, "view_frames", {**everything, "track_id": "sound"}
        ),
        await view_case("missing field", talk, both, "get_transcript", {"start_ms": 0}),
        await view_case("empty range", talk, both, "get_transcript", {"start_ms": 5, "end_ms": 5}),
        await view_case(
            "long range", talk, both, "get_transcript", {"start_ms": 0, "end_ms": 600_001}
        ),
        await view_case("empty query", talk, both, "find_in_transcript", {"query": ""}),
        await view_case("negative", talk, both, "get_silences", {"min_ms": -1}),
        await view_case(
            "reversed silences", talk, both, "get_silences", {"start_ms": 5, "end_ms": 5}
        ),
    ]
    for tool in tools:  # the audio track, an overlay track, and no such track
        base = everything if tool in ("get_transcript", "view_frames") else {}
        base = {"query": "part"} if tool == "find_in_transcript" else base
        for track in ("sound", "text", "nope", None):
            arguments = {**base, "track_id": track}
            cases.append(await view_case(f"{tool} on {track}", layered, both, tool, arguments))
    for layer in ("silences", "transcript", "shots", "captions"):
        waiting = indexes(index("a1").said(0, s(1), "um").silence(s(1), s(2)).pending(layer))
        for tool in ("get_silences", "find_fillers"):
            cases.append(await view_case(f"{layer} pending, {tool}", talk, waiting, tool, {}))
    for budget in (0, 60, 61, 130, 200, 330, 500):
        cases.append(
            await view_case(f"budget {budget}", talk, both, "find_fillers", {}, budget=budget)
        )
    return cases


WORDS = "um uh Umm, hmm. okay so the so, second part Ça don't 'er' Mm-hmm um… ERM".split()  # noqa: SIM905


async def random_view(rng: random.Random, number: int) -> Json:
    media = [a(f"a{i}", rng.randint(1, 30_000), has_audio=rng.random() < 0.9) for i in range(3)]
    builder = project(fps=rng.choice([24, 30, 60]))
    if rng.random() < 0.3:
        builder.audio_track("sound")
    for i in range(rng.randint(0, 6)):
        asset = rng.choice(media)
        lo = rng.randrange(asset.duration_ms)
        builder.gap(s(rng.choice([0, 0, 0, 1.5])))
        builder.clip(f"c{i}", asset=asset, src=(lo, rng.randint(lo + 1, asset.duration_ms)))
    footage: list[IndexBuilder] = []
    for asset in media:
        idx = index(asset.id, rng.choice([None, "same.mp4"]))
        for _ in range(rng.randint(0, 5)):
            lo = rng.randrange(asset.duration_ms)
            hi = rng.randint(lo + 1, asset.duration_ms)
            idx.said(lo, hi, " ".join(rng.choices(WORDS, k=rng.randint(1, 6))))
        edges = sorted(rng.choices(range(asset.duration_ms + 1), k=2 * rng.randint(0, 4)))
        for lo, hi in zip(edges[::2], edges[1::2], strict=True):
            idx.silence(lo, hi)
        layers = ("silences", "transcript", "shots", "captions")
        pending = [x for x in layers if rng.random() < 0.1]
        idx.pending(*pending)
        texts = [None] if "captions" in pending else [None, "", "a desk", "naïve “shot”"]
        for lo, hi in zip([0, *edges], [*edges, asset.duration_ms], strict=True):
            idx.shot(lo, hi, rng.choice(texts))
        if rng.random() < 0.9:
            footage.append(idx)
    end = max(1, builder.document().duration_ms)
    lo, hi = sorted((rng.randint(0, end), rng.randint(0, end)))
    tool, arguments = rng.choice(
        [
            ("get_transcript", {"start_ms": lo, "end_ms": hi}),
            ("find_in_transcript", {"query": " ".join(rng.choices(WORDS, k=rng.randint(1, 2)))}),
            ("get_silences", rng.choice([{}, {"start_ms": lo}, {"end_ms": hi, "min_ms": 0}])),
            ("find_fillers", {}),
            ("view_frames", {"start_ms": lo, "end_ms": hi, "count": rng.randint(1, 8)}),
        ]
    )
    if rng.random() < 0.2:
        arguments = {**arguments, "track_id": rng.choice(["sound", "video", "text"])}
    budget = rng.choice([12_000, 12_000, 400, 150])
    return await view_case(
        f"random {number}", builder, indexes(*footage), tool, arguments, budget=budget
    )


# --- whole runs ---


def call(name: str, call_id: str = "x", **arguments: Any) -> ToolCall:
    return ToolCall(call_id, name, json.dumps(arguments))


def use(*calls: ToolCall) -> LLMResponse:
    return LLMResponse(tool_calls=list(calls))


async def run_case(
    name: str,
    builder: ProjectBuilder,
    script: list[LLMResponse | None],
    *,
    footage: dict[AssetId, FootageIndex] | None = None,
    vision: bool = False,
    mode: str = "apply",
    max_llm_calls: int = 16,
) -> Json:
    """`script` holds the model's replies; None is a failed model call."""
    doc, ctx = builder.build()
    llm = FakeLLMClient([LLMError("boom") if step is None else step for step in script])
    context = PerceptionContext(footage or {}, FakeFrames() if vision else None, 6)
    case: Json = {
        "name": name,
        **world(doc, ctx, footage or {}),
        "prompt": "Edit “it”",
        "vision": vision,
        "mode": mode,
        "max_llm_calls": max_llm_calls,
        "script": [step and asdict(step) for step in script],
    }
    try:
        result = await run_agent(
            case["prompt"],
            doc,
            ctx,
            llm,
            perception=context,
            max_llm_calls=max_llm_calls,
            mode=mode,
        )
        case["result"] = {
            "reply": result.reply,
            "document": result.document.model_dump(mode="json"),
            "operations": [x.to_dict() for x in result.applied],
            "llm_calls": result.llm_calls,
            "looked_at": result.looked_at,
        }
    except AgentFailed as err:
        case["failure"] = {"code": err.code, "message": err.message, "details": err.details}
    # Each request repeats the earlier messages, so only what changed since then is kept.
    case["requests"] = []
    before: list[Any] = []
    for request in llm.requests:
        same = [i < len(before) and before[i] == message for i, message in enumerate(request)]
        case["requests"].append(["same" if x else m for x, m in zip(same, request, strict=True)])
        before = request
    return case


async def runs() -> list[Json]:
    def clips() -> ProjectBuilder:
        base = project().clip("c1", asset=a("a1", s(15))).clip("c2", asset=a("a2", s(20)))
        return base.clip("c3", asset=a("é3", s(10), fps=24)).asset(
            a("music", s(60), has_video=False)
        )

    done = LLMResponse(content="  Done it. \n")
    look = [use(call("view_frames", f"v{i}", start_ms=0, end_ms=s(1), count=2)) for i in range(4)]
    talk = indexes(
        index("a1").said(s(1), s(3), "um okay so").silence(s(4), s(5)).shot(0, s(15), "a “desk”"),
        index("a2").pending("transcript", "captions"),
    )
    everything = [
        use(
            call("split_clip", clip_id="c1", at_ms="5000"),
            call("delete_clip", clip_id="n1", ripple=True),
        ),
        use(
            call(
                "remove_ranges",
                ranges=[{"start_ms": 100, "end_ms": 900}, {"start_ms": 2000, "end_ms": 3000}],
            )
        ),
        use(
            call(
                "add_text",
                text="Tïtle 🎬",
                timeline_start_ms=0,
                duration_ms=3000,
                style={"color": "#FF0000"},
            )
        ),
        use(
            call(
                "add_clip",
                asset_id="a2",
                timeline_start_ms=0,
                source_out_ms=2000,
                new_track={"kind": "video"},
            )
        ),
        use(call("add_track", kind="audio"), call("update_track", track_id="n1", muted=True)),
        use(call("get_project"), call("list_assets"), call("get_media_info", asset_id="é3")),
        done,
    ]
    broken = use(
        ToolCall("b1", "explode", "{}"),
        ToolCall("b2", "split_clip", "{not json"),
        ToolCall("b3", "split_clip", "[1]"),
        ToolCall("b4", "split_clip", '{"clip_id": "c1"}'),
        ToolCall("b5", "delete_track", '{"track_id": "video", "force": true}'),
        ToolCall("b6", "get_project", ""),
        ToolCall("b7", "view_frames", '{"start_ms": 0, "end_ms": 5}'),
    )
    return [
        await run_case("every kind of edit", clips(), everything, footage=talk),
        await run_case("plan mode", clips(), [done], footage=talk, mode="propose"),
        await run_case("empty project", project(), [LLMResponse(content=None)]),
        await run_case("bad calls", clips(), [broken, done]),
        await run_case(
            "footage tools",
            clips(),
            [use(call("find_fillers"), call("get_silences", "y")), done],
            footage=talk,
        ),
        await run_case("frames", clips(), [*look, done], footage=talk, vision=True),
        await run_case(
            "two looks in one turn",
            clips(),
            [
                use(
                    call("view_frames", "v1", start_ms=0, end_ms=0),
                    call("view_frames", "v2", start_ms=5, end_ms=5),
                ),
                done,
            ],
            vision=True,
        ),
        await run_case(
            "step limit", clips(), [use(call("delete_clip", clip_id="c1"))] * 2, max_llm_calls=2
        ),
        await run_case(
            "model fails", clips(), [LLMResponse("Hm", [call("delete_clip", clip_id="c1")]), None]
        ),
    ]


def revisions() -> list[Json]:
    def case(name: str, reply: str, count: int, stale: bool, feedback: list[str]) -> Json:
        ops = [
            {"op": "x", "params": {"b": [i, True], "a": "é"}, "created_ids": []}
            for i in range(count)
        ]
        given = {
            "root_prompt": "Cut it",
            "feedback": feedback,
            "previous_reply": reply,
            "previous_operations": ops,
            "stale": stale,
        }
        prompt = build_revise_prompt("Cut it", feedback, reply, ops, stale)
        return {"name": name, "request": given, "prompt": prompt}

    return [
        case("basic", "Cut 3.", 1, False, ["keep the pause"]),
        case("stale, no operations", "x", 0, True, ["first", "second"]),
        case("at the limits", "é" * 4000, 50, False, ["a"]),
        case("over the limits", "é" * 4001, 53, False, ["a"]),
    ]


async def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--random", type=int, default=0, help="only this many random views")
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    def write(name: str, data: Any) -> None:
        text = json.dumps(data, ensure_ascii=False, separators=(",", ":"))
        (args.out / name).write_text(text + "\n", encoding="utf-8")

    rng = random.Random(args.seed)
    if args.random:
        write("agent_views.json", [await random_view(rng, i) for i in range(args.random)])
        return
    write("agent_tools.json", tool_definitions(vision=True))
    views = await chosen_views()
    write("agent_views.json", views + [await random_view(rng, i) for i in range(40)])
    write("agent_runs.json", {"runs": await runs(), "revisions": revisions()})


if __name__ == "__main__":
    asyncio.run(main())
