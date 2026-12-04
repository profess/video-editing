"""Perception tools and the loop's image messages (plan 03 §4.7), with fake frames and LLM."""

import base64
import json
from collections.abc import Sequence
from typing import Any

import pytest

from app.agent.llm import FakeLLMClient, LLMResponse, Message, tool_call
from app.agent.loop import OMITTED_FRAMES, run_agent
from app.agent.perception import PerceptionContext, run_perception_tool
from app.domain.document import ProjectDocument
from app.operations import OperationError
from tests.support.assertions import assert_timeline
from tests.support.dsl import IndexBuilder, ProjectBuilder, a, index, indexes, project, s
from tests.support.fakes import FakeFrames

A1, A2 = a("a1", s(20)), a("a2", s(10))


def talk() -> tuple[ProjectBuilder, IndexBuilder]:
    """c1 = a1 10-20 s placed first, c2 = a1 0-10 s second (so timeline != source time)."""
    builder = (
        project().clip("c1", asset=A1, src=(s(10), s(20))).clip("c2", asset=A1, src=(0, s(10)))
    )
    idx = (
        index("a1")
        .said(s(1), s(3), "okay so this is")
        .said(s(11), s(13), "um the second part")
        .said(s(15), s(16), "okay so")
    )
    return builder, idx


async def look(
    doc: ProjectDocument, tool: str, pctx: PerceptionContext, **arguments: Any
) -> dict[str, Any]:
    return (await run_perception_tool(doc, tool, arguments, pctx)).data


async def test_get_transcript_returns_words_in_timeline_ms() -> None:
    builder, idx = talk()
    data = await look(
        builder.document(),
        "get_transcript",
        PerceptionContext(indexes(idx)),
        start_ms=0,
        end_ms=s(3),
    )
    assert [(w["start_ms"], w["end_ms"], w["text"]) for w in data["words"]] == [
        (s(1), s(1.5), "um"),
        (s(1.5), s(2), "the"),
        (s(2), s(2.5), "second"),
        (s(2.5), s(3), "part"),
    ]


async def test_get_transcript_reports_pending_transcription() -> None:
    builder, idx = talk()
    data = await look(
        builder.document(),
        "get_transcript",
        PerceptionContext(indexes(idx.pending("transcript"))),
        start_ms=0,
        end_ms=s(5),
    )
    assert data["words"] == [] and data["pending"] == ["a1.mp4"]


async def test_find_in_transcript_ignores_case_and_punctuation() -> None:
    builder, idx = talk()
    data = await look(
        builder.document(), "find_in_transcript", PerceptionContext(indexes(idx)), query="Okay, so"
    )
    assert data["total"] == 2
    assert [(m["start_ms"], m["end_ms"], m["text"]) for m in data["matches"]] == [
        (s(5), s(6), "okay so"),  # source 15-16 s is in c1 (timeline 0-10 s)
        (s(11), s(12), "okay so"),  # source 1-2 s is in c2 (timeline 10-20 s)
    ]


async def test_view_frames_maps_timeline_to_source_and_labels_gaps() -> None:
    doc = (
        project().clip("c1", asset=A1, src=(s(10), s(14))).gap(s(2)).clip("c2", asset=A2).document()
    )
    frames = FakeFrames()
    seen = await run_perception_tool(
        doc,
        "view_frames",
        {"start_ms": 0, "end_ms": s(16), "count": 5},
        PerceptionContext(frames=frames, view_calls_left=2),
    )
    assert [(f["at_ms"], f["kind"]) for f in seen.data["frames"]] == [
        (0, "clip"),
        (s(4), "gap"),
        (s(8), "clip"),
        (s(12), "clip"),
        (s(16), "clip"),
    ]
    assert frames.requests == [("a1", s(10)), ("a2", s(2)), ("a2", s(6)), ("a2", s(9.999))]
    assert [label for label, _ in seen.images] == [
        "Frame at 0 ms",
        "Frame at 8000 ms",
        "Frame at 12000 ms",
        "Frame at 16000 ms",
    ]
    assert seen.data["spacing_ms"] == s(4) and seen.data["calls_left"] == 1


async def test_view_frames_steps_back_when_the_last_frame_cannot_be_decoded() -> None:
    doc = project().clip("c1", asset=A2).document()
    frames = FakeFrames(unavailable={("a2", s(9.999))})
    seen = await run_perception_tool(
        doc,
        "view_frames",
        {"start_ms": s(10), "end_ms": s(10), "count": 1},
        PerceptionContext(frames=frames, view_calls_left=1),
    )
    assert frames.requests == [("a2", s(9.999)), ("a2", s(9.749))]
    assert seen.data["frames"] == [{"at_ms": s(10), "kind": "clip"}]


def frames_left(calls: int) -> PerceptionContext:
    return PerceptionContext(frames=FakeFrames(), view_calls_left=calls)


@pytest.mark.parametrize(
    ("arguments", "pctx", "rule"),
    [
        ({"start_ms": 0, "end_ms": s(5)}, frames_left(0), "view_limit"),
        ({"start_ms": 0, "end_ms": s(99)}, frames_left(1), "outside_timeline"),
        (
            {"start_ms": 0, "end_ms": s(5)},
            PerceptionContext(view_calls_left=1),
            "frames_unavailable",
        ),
        ({"start_ms": s(5), "end_ms": 0}, frames_left(1), "params_invalid"),
        ({"start_ms": 0, "end_ms": s(5), "count": 9}, frames_left(1), "params_invalid"),
    ],
    ids=["no calls left", "past the end", "no frame source", "reversed", "too many frames"],
)
async def test_view_frames_rejections(
    arguments: dict[str, int], pctx: PerceptionContext, rule: str
) -> None:
    doc = project().clip("c1", asset=A2).document()
    with pytest.raises(OperationError) as err:
        await run_perception_tool(doc, "view_frames", arguments, pctx)
    assert err.value.rule == rule


# --- the loop ---


def calls(*tool_calls: Any) -> LLMResponse:
    return LLMResponse(tool_calls=list(tool_calls))


def image_labels(message: Message) -> list[str]:
    return [p["text"] for p in message["content"] if p["type"] == "text"][1:]


async def test_view_frames_results_reach_the_model_as_one_image_message() -> None:
    doc, ctx = project().clip("c1", asset=A2).build()
    llm = FakeLLMClient(
        [
            calls(
                tool_call("view_frames", "v1", start_ms=0, end_ms=s(2), count=2),
                tool_call("get_transcript", "g1", start_ms=0, end_ms=s(2)),
            ),
            LLMResponse(content="Looked."),
        ]
    )
    result = await run_agent(
        "look", doc, ctx, llm, perception=PerceptionContext(frames=FakeFrames(), view_calls_left=6)
    )
    second = llm.requests[1]
    assert [m["role"] for m in second[-4:]] == ["assistant", "tool", "tool", "user"]
    assert json.loads(second[-3]["content"])["ok"] is True
    assert image_labels(second[-1]) == ["Frame at 0 ms", "Frame at 2000 ms"]
    image = next(p for p in second[-1]["content"] if p["type"] == "image_url")
    assert base64.b64decode(image["image_url"]["url"].split(",")[1]) == b"a2@0"
    assert [x["tool"] for x in result.looked_at] == ["view_frames", "get_transcript"]
    assert result.applied == []


async def test_only_the_two_newest_image_batches_stay_in_the_conversation() -> None:
    doc, ctx = project().clip("c1", asset=A2).build()
    view = [
        calls(tool_call("view_frames", f"v{i}", start_ms=0, end_ms=s(1), count=1)) for i in range(3)
    ]
    llm = FakeLLMClient([*view, LLMResponse(content="Done.")])
    await run_agent(
        "look", doc, ctx, llm, perception=PerceptionContext(frames=FakeFrames(), view_calls_left=6)
    )
    last = llm.requests[-1]
    user_contents = [m["content"] for m in last if m["role"] == "user"][1:]
    assert user_contents[0] == OMITTED_FRAMES
    assert all(isinstance(c, list) for c in user_contents[1:]) and len(user_contents) == 3


async def test_footage_log_is_in_the_prompt_and_edits_use_timeline_times() -> None:
    builder, idx = talk()
    doc, ctx = builder.build()

    def cut_the_match(messages: Sequence[Message]) -> LLMResponse:
        match = json.loads(messages[-1]["content"])["data"]["matches"][0]
        return calls(
            tool_call(
                "remove_ranges", ranges=[{"start_ms": match["start_ms"], "end_ms": match["end_ms"]}]
            )
        )

    llm = FakeLLMClient(
        [
            calls(tool_call("find_in_transcript", query="okay so")),
            cut_the_match,
            LLMResponse(content="Cut."),
        ]
    )
    result = await run_agent("cut it", doc, ctx, llm, perception=PerceptionContext(indexes(idx)))
    system = llm.requests[0][0]["content"]
    assert '[00:05.000 = 5000 → 00:06.000 = 6000] SAID: "okay so"' in system
    assert_timeline(result.document, "[c1 0s-5s a1@10s] [n1 5s-9s a1@16s] [c2 9s-19s a1@0s]")
    assert [op.op for op in result.applied] == ["remove_ranges"]


# --- silences and fillers (plan 06) ---


def pauses() -> IndexBuilder:
    """Source silences: a short one (300 ms) and three of at least 1 s."""
    return (
        index("a1")
        .silence(s(1), s(1.3))
        .silence(s(2), s(3))
        .silence(s(5), s(7))
        .silence(s(10), s(11))
    )


@pytest.mark.parametrize(
    ("arguments", "expected"),
    [
        ({}, [(s(2), s(3)), (s(5), s(7)), (s(10), s(11))]),
        ({"min_ms": s(1.5)}, [(s(5), s(7))]),
        ({"min_ms": 0}, [(s(1), s(1.3)), (s(2), s(3)), (s(5), s(7)), (s(10), s(11))]),
        ({"start_ms": s(6)}, [(s(6), s(7)), (s(10), s(11))]),
        ({"end_ms": s(5.4)}, [(s(2), s(3))]),
        (
            {"start_ms": s(2.5), "end_ms": s(10.6)},
            [(s(2.5), s(3)), (s(5), s(7)), (s(10), s(10.6))],
        ),
    ],
    ids=[
        "all of at least 500 ms",
        "min_ms filters",
        "min_ms 0 keeps short ones",
        "start only, clamped",
        "end only, clamped then too short",
        "range clamps both edges",
    ],
)
async def test_get_silences(arguments: dict[str, int], expected: list[tuple[int, int]]) -> None:
    doc = project().clip("c1", asset=A1).document()
    data = await look(doc, "get_silences", PerceptionContext(indexes(pauses())), **arguments)
    assert [(x["start_ms"], x["end_ms"]) for x in data["silences"]] == expected
    assert "note" not in data


async def test_get_silences_uses_timeline_times() -> None:
    doc = project().clip("c1", asset=A1, src=(s(4), s(20))).document()
    data = await look(doc, "get_silences", PerceptionContext(indexes(pauses())))
    assert [(x["start_ms"], x["end_ms"]) for x in data["silences"]] == [(s(1), s(3)), (s(6), s(7))]


@pytest.mark.parametrize(
    ("idx", "expected"),
    [
        (
            pauses().pending("silences"),
            {
                "silences": [],
                "pending": ["a1.mp4"],
                "note": "silence detection is still running for these files",
            },
        ),
        (
            pauses().pending("transcript"),
            {
                "silences": [
                    {"start_ms": s(2), "end_ms": s(3)},
                    {"start_ms": s(5), "end_ms": s(7)},
                    {"start_ms": s(10), "end_ms": s(11)},
                ]
            },
        ),
        (
            index("a1"),
            {
                "silences": [],
                "note": "no silence of at least 500 ms found in the range "
                "(or no audio, or silence detection failed)",
            },
        ),
    ],
    ids=["pending silences", "pending transcript gives no note", "nothing found"],
)
async def test_get_silences_notes(idx: IndexBuilder, expected: dict[str, Any]) -> None:
    doc = project().clip("c1", asset=A1).document()
    assert await look(doc, "get_silences", PerceptionContext(indexes(idx))) == expected


@pytest.mark.parametrize(
    "arguments",
    [{"start_ms": s(5), "end_ms": s(5)}, {"start_ms": s(5), "end_ms": s(2)}, {"min_ms": -1}],
    ids=["empty range", "reversed", "negative min_ms"],
)
async def test_get_silences_rejections(arguments: dict[str, int]) -> None:
    doc = project().clip("c1", asset=A1).document()
    with pytest.raises(OperationError) as err:
        await look(doc, "get_silences", PerceptionContext(indexes(pauses())), **arguments)
    assert err.value.rule == "params_invalid"


async def test_find_fillers_finds_every_spelling_in_timeline_ms() -> None:
    doc = project().clip("c1", asset=A1).document()
    idx = index("a1").said(0, s(6), "Um okay so ah hello Hmm.")
    data = await look(doc, "find_fillers", PerceptionContext(indexes(idx)))
    assert [(f["start_ms"], f["end_ms"], f["text"]) for f in data["fillers"]] == [
        (0, s(1), "Um"),
        (s(3), s(4), "ah"),
        (s(5), s(6), "Hmm."),
    ]
    assert data["total"] == 3 and "note" not in data


@pytest.mark.parametrize(
    ("word", "filler"),
    [
        ("Ummm,", True),
        ("mmm", True),
        ("Uhh.", True),
        ("Erm", True),
        ("mhm", True),
        ("umbrella", False),
        ("ahead", False),
        ("Mm-hmm", False),  # two tokens: hyphenated forms are not matched (accepted)
        ("okay", False),
    ],
)
async def test_find_fillers_word_table(word: str, filler: bool) -> None:
    doc = project().clip("c1", asset=A1).document()
    idx = index("a1").said(0, s(1), word)
    data = await look(doc, "find_fillers", PerceptionContext(indexes(idx)))
    assert data["total"] == (1 if filler else 0)


async def test_find_fillers_skips_cut_footage_and_shifts_later_ones() -> None:
    doc = project().clip("c1", asset=A1, src=(s(2), s(20))).document()
    idx = index("a1").said(0, s(6), "Um okay so ah hello Hmm.")
    data = await look(doc, "find_fillers", PerceptionContext(indexes(idx)))
    assert [(f["start_ms"], f["end_ms"], f["text"]) for f in data["fillers"]] == [
        (s(1), s(2), "ah"),
        (s(3), s(4), "Hmm."),
    ]


async def test_find_fillers_reports_pending_transcription() -> None:
    doc = project().clip("c1", asset=A1).document()
    data = await look(
        doc, "find_fillers", PerceptionContext(indexes(index("a1").pending("transcript")))
    )
    assert data["fillers"] == [] and data["pending"] == ["a1.mp4"]
