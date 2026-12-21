"""The footage index on the timeline: map_to_timeline and the footage log (plan 03 §4.1, §4.6)."""

from dataclasses import dataclass, field

import pytest

from app.agent.footage_log import NO_INDEX, TRANSCRIPT_OMITTED, format_footage_log
from app.domain.footage import TimelineFootage, map_to_timeline
from app.domain.types import AssetId
from tests.support.dsl import IndexBuilder, ProjectBuilder, a, index, indexes, project, s

A1 = a("a1", s(20))

Span = tuple[int, int]


def assert_footage(
    tl: TimelineFootage,
    *,
    silences: list[Span] | None = None,
    shots: list[tuple[int, int, str | None]] | None = None,
    said: list[tuple[int, int, str]] | None = None,
    pending: dict[str, list[str]] | None = None,
) -> None:
    """Compare the timeline footage in (start, end[, text]) tuples; omitted parts unchecked."""
    if silences is not None:
        assert [(x.start_ms, x.end_ms) for x in tl.silences] == silences
    if shots is not None:
        assert [(x.start_ms, x.end_ms, x.caption) for x in tl.shots] == shots
    if said is not None:
        assert [(x.start_ms, x.end_ms, x.text) for x in tl.sentences] == said
    if pending is not None:
        assert {k: list(v) for k, v in tl.pending.items()} == pending


@dataclass
class Case:
    id: str
    timeline: ProjectBuilder
    index: IndexBuilder
    silences: list[Span] | None = None
    shots: list[tuple[int, int, str | None]] | None = None
    said: list[tuple[int, int, str]] | None = None
    pending: dict[str, list[str]] = field(default_factory=dict)


CASES = [
    Case(
        "trimmed clip: items are clamped and shifted",
        project().clip("c1", asset=A1, src=(s(5), s(15))),
        index("a1").silence(s(2), s(6)).silence(s(14), s(18)).shot(0, s(10), "intro"),
        silences=[(0, s(1)), (s(9), s(10))],
        shots=[(0, s(5), "intro")],
    ),
    Case(
        "a word belongs where its midpoint is (never cut in half)",
        project().clip("c1", asset=A1, src=(s(5), s(15))),
        index("a1").said(s(4), s(6), "hello there"),  # hello 4-5 s, there 5-6 s
        said=[(0, s(1), "there")],
    ),
    Case(
        "the times of a word that a cut runs through end at the cut",
        project().clip("c1", asset=A1, src=(s(5), s(15))),
        index("a1").said(s(4.5), s(6), "um").said(s(14), s(15.8), "okay"),
        said=[(0, s(1), "um"), (s(9), s(10), "okay")],
    ),
    Case(
        "reordered clips of one asset follow timeline order",
        project().clip("c1", asset=A1, src=(s(10), s(20))).clip("c2", asset=A1, src=(0, s(10))),
        index("a1").silence(s(8), s(12)),
        silences=[(0, s(2)), (s(18), s(20))],
    ),
    Case(
        "a gap shifts what follows",
        project().gap(s(5)).clip("c1", asset=A1, src=(0, s(4))),
        index("a1").shot(0, s(4), "desk").said(s(1), s(2), "hi"),
        shots=[(s(5), s(9), "desk")],
        said=[(s(6), s(7), "hi")],
    ),
    Case(
        "silences touching across contiguous clips merge",
        project().clip("c1", asset=A1, src=(0, s(5))).clip("c2", asset=A1, src=(s(5), s(10))),
        index("a1").silence(s(4), s(6)).shot(0, s(10), "x"),
        silences=[(s(4), s(6))],
        shots=[(0, s(5), "x"), (s(5), s(10), "x")],
    ),
    Case(
        "layers still running are reported and contribute nothing",
        project().clip("c1", asset=A1),
        index("a1").said(s(1), s(2), "hi").silence(s(3), s(4)).pending("transcript"),
        silences=[(s(3), s(4))],
        said=[],
        pending={"a1.mp4": ["transcript"]},
    ),
]


@pytest.mark.parametrize("case", CASES, ids=lambda c: c.id)
def test_map_to_timeline(case: Case) -> None:
    tl = map_to_timeline(case.timeline.document(), indexes(case.index))
    assert_footage(
        tl, silences=case.silences, shots=case.shots, said=case.said, pending=case.pending
    )


def test_assets_without_an_index_contribute_nothing() -> None:
    tl = map_to_timeline(project().clip("c1", asset=A1).document(), {})
    assert not tl.has_anything and tl.pending == {}


def test_words_are_listed_in_timeline_order() -> None:
    doc = project().clip("c1", asset=A1, src=(s(10), s(20))).clip("c2", asset=A1, src=(0, s(10)))
    tl = map_to_timeline(
        doc.document(), indexes(index("a1").said(s(1), s(2), "first").said(s(11), s(12), "second"))
    )
    assert [w.text.strip() for w in tl.words()] == ["second", "first"]
    assert tl.words()[0].start_ms == s(1)


# --- footage log ---


def log_of(builder: ProjectBuilder, idx: IndexBuilder, budget: int = 12_000) -> str:
    return format_footage_log(map_to_timeline(builder.document(), indexes(idx)), budget)


def test_log_lines_show_exact_ms_in_timeline_order_shot_said_silence() -> None:
    log = log_of(
        project().clip("c1", asset=A1),
        index("a1")
        .shot(s(12.34), s(15.9), "a person at a desk")
        .said(s(12.34), s(14), "So today")
        .silence(s(12.34), s(13)),
    )
    assert log.splitlines() == [
        "[00:12.340 = 12340 → 00:15.900 = 15900] SHOT: a person at a desk",
        '[00:12.340 = 12340 → 00:14.000 = 14000] SAID: "So today"',
        "[00:12.340 = 12340 → 00:13.000 = 13000] SILENCE",
    ]


def test_log_drops_speech_first_then_truncates_with_a_note() -> None:
    builder = project().clip("c1", asset=A1)
    idx = index("a1").shot(0, s(10), "one").shot(s(10), s(20), "two").said(s(1), s(2), "hi there")
    full = log_of(builder, idx)
    assert "SAID" in full

    no_speech = log_of(builder, idx, budget=len(full) - 1)
    assert "SAID" not in no_speech and TRANSCRIPT_OMITTED in no_speech
    assert no_speech.count("SHOT") == 2

    first_line = no_speech.splitlines()[0]
    truncated = log_of(builder, idx, budget=len(first_line) + 1)
    assert truncated.splitlines()[0] == first_line
    assert "Log truncated at 00:10.000 = 10000" in truncated
    assert "get_silences" in truncated and "view_frames" not in truncated


def test_log_lists_files_still_indexing() -> None:
    log = log_of(project().clip("c1", asset=A1), index("a1").pending("transcript", "captions"))
    assert log.splitlines() == [NO_INDEX, "Still indexing a1.mp4: transcript, captions"]


def test_log_without_any_index() -> None:
    doc = project().clip("c1", asset=A1).document()
    assert (
        format_footage_log(map_to_timeline(doc, {AssetId("other"): index("x").build()})) == NO_INDEX
    )
