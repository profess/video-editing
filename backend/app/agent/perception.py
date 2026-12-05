"""Perception tools: read-only tools that let the agent look at the footage (plan 03 §4.7).

They are not operations: they do I/O (frame grabs) and never change the document, so they
live here rather than in the operation registry. Every handler maps the footage index onto
the *current* working document, so all times are current timeline ms.
"""

import re
from collections.abc import Awaitable, Callable, Mapping
from dataclasses import dataclass, field
from typing import Any

from pydantic import BaseModel, Field, model_validator

from app.domain.document import AnyClip, ClipTrack, ProjectDocument
from app.domain.footage import FootageIndex, TimelineFootage, Word, map_to_timeline
from app.domain.types import AssetId, Ms, TrackId
from app.media.frames import FrameSource, FrameUnavailable
from app.operations.common import find_track
from app.operations.registry import OperationError, parse_params
from app.operations.remove_ranges import MAX_RANGES

MAX_TRANSCRIPT_SPAN_MS = 600_000
MAX_WORDS = 2_000
MAX_MATCHES = 20
MAX_FRAMES = 8
END_RETRY_MS = 250
MAX_CUT_RANGES = MAX_RANGES
"""Results meant to be cut are capped at what one remove_ranges call accepts."""

FILLER_WORDS: frozenset[str] = frozenset({"um", "uh", "uhm", "ah", "er", "erm", "hm", "m", "mhm"})
"""Filler spellings with repeated letters collapsed: um/umm/ummm -> um, hmm -> hm, mm/mmm -> m."""


@dataclass
class PerceptionContext:
    """What perception tools need during one agent run."""

    indexes: Mapping[AssetId, FootageIndex] = field(default_factory=dict)
    frames: FrameSource | None = None
    view_calls_left: int = 0


@dataclass
class PerceptionResult:
    data: dict[str, Any]
    images: list[tuple[str, bytes]] = field(default_factory=list)
    """(label, JPEG) pairs, shown to the model in a user message after the tool results."""


class _TrackParams(BaseModel):
    track_id: TrackId | None = Field(
        default=None, description="Track to inspect. Defaults to the main video track."
    )


class _Range(_TrackParams):
    start_ms: Ms = Field(ge=0, description="Timeline start (ms).")
    end_ms: Ms = Field(ge=0, description="Timeline end (ms).")


class GetTranscriptParams(_Range):
    """Return the spoken words between two timeline times, each with its exact timeline
    start and end (ms). Use it for word-level detail the footage log leaves out."""

    @model_validator(mode="after")
    def _check(self) -> "GetTranscriptParams":
        if self.end_ms <= self.start_ms:
            raise ValueError("end_ms must be greater than start_ms")
        if self.end_ms - self.start_ms > MAX_TRANSCRIPT_SPAN_MS:
            raise ValueError(f"the range may span at most {MAX_TRANSCRIPT_SPAN_MS} ms")
        return self


class FindInTranscriptParams(_TrackParams):
    """Find where a word or phrase is said. Returns every match (up to 20) with its timeline
    start and end (ms). Matching ignores case and punctuation."""

    query: str = Field(min_length=1, max_length=200, description="Word or phrase to find.")


class GetSilencesParams(_TrackParams):
    """Return the silent ranges (no sound) on the current timeline, each with its exact
    timeline start and end (ms). Optionally only between start_ms and end_ms, and only
    pauses of at least min_ms. To cut silences, pass these ranges unchanged to one
    remove_ranges call."""

    start_ms: Ms | None = Field(
        default=None, ge=0, description="Timeline start (ms). Default: start of the timeline."
    )
    end_ms: Ms | None = Field(
        default=None, ge=0, description="Timeline end (ms). Default: end of the timeline."
    )
    min_ms: Ms = Field(default=Ms(500), ge=0, description="Shortest silence to return (ms).")

    @model_validator(mode="after")
    def _check(self) -> "GetSilencesParams":
        if self.start_ms is not None and self.end_ms is not None and self.end_ms <= self.start_ms:
            raise ValueError("end_ms must be greater than start_ms")
        return self


class FindFillersParams(_TrackParams):
    """Return every filler word (um, uh, ah, er, hmm, in any spelling) on the current
    timeline, each with its exact timeline start and end (ms). Cut them with one
    remove_ranges call."""


class ViewFramesParams(_Range):
    """Look at the video: returns `count` frames evenly spaced from start_ms to end_ms (both
    included), as images labeled with their timeline time. Use it to check what is on screen
    and to find the exact moment of a visual event: look at a wide range first, then narrow
    it down. Frames show the source video without the project's text overlays."""

    count: int = Field(default=6, ge=1, le=MAX_FRAMES, description="Number of frames (1-8).")

    @model_validator(mode="after")
    def _check(self) -> "ViewFramesParams":
        if self.end_ms < self.start_ms:
            raise ValueError("end_ms must not be before start_ms")
        return self


Handler = Callable[[ProjectDocument, Any, PerceptionContext], Awaitable[PerceptionResult]]


@dataclass(frozen=True)
class PerceptionSpec:
    name: str
    params_model: type[BaseModel]
    handler: Handler
    mutates: bool = False  # duck-types OperationSpec for parse_params and tool generation
    needs_vision: bool = False
    """Returns images: offered only when the agent model accepts them (LLM_AGENT_VISION)."""

    @property
    def description(self) -> str:
        return " ".join((self.params_model.__doc__ or self.name).split())


def _inspect_track(doc: ProjectDocument, op: str, track_id: TrackId | None) -> ClipTrack:
    track = doc.main_track if track_id is None else find_track(doc, op, track_id)
    if track.kind == "overlay" or (op == "view_frames" and track.kind != "video"):
        raise OperationError(
            op, "track_kind_mismatch", "select a compatible media track", "track_id"
        )
    return track


def _footage(
    doc: ProjectDocument, pctx: PerceptionContext, op: str, track_id: TrackId | None
) -> TimelineFootage:
    track = _inspect_track(doc, op, track_id)
    return map_to_timeline(doc, pctx.indexes, track.id)


def _word_dict(word: Word) -> dict[str, Any]:
    return {"start_ms": word.start_ms, "end_ms": word.end_ms, "text": word.text.strip()}


def _transcript_note(tl: TimelineFootage) -> dict[str, Any]:
    pending = sorted(name for name, layers in tl.pending.items() if "transcript" in layers)
    if pending:
        return {"pending": pending, "note": "transcription is still running for these files"}
    if not tl.sentences:
        return {"note": "no speech found (no audio, nothing said, or transcription failed)"}
    return {}


async def get_transcript(
    doc: ProjectDocument, p: GetTranscriptParams, pctx: PerceptionContext
) -> PerceptionResult:
    tl = _footage(doc, pctx, "get_transcript", p.track_id)
    words = [w for w in tl.words() if p.start_ms <= (w.start_ms + w.end_ms) // 2 < p.end_ms]
    data: dict[str, Any] = {"words": [_word_dict(w) for w in words[:MAX_WORDS]]}
    if len(words) > MAX_WORDS:
        data["truncated_at_ms"] = words[MAX_WORDS].start_ms
    return PerceptionResult({**data, **_transcript_note(tl)})


def normalize_tokens(text: str) -> list[str]:
    """Lowercase words without punctuation (apostrophes inside words are kept)."""
    return [t.strip("'") for t in re.sub(r"[^\w']+", " ", text.lower()).split() if t.strip("'")]


async def find_in_transcript(
    doc: ProjectDocument, p: FindInTranscriptParams, pctx: PerceptionContext
) -> PerceptionResult:
    tl = _footage(doc, pctx, "find_in_transcript", p.track_id)
    query = normalize_tokens(p.query)
    words = tl.words()
    tokens: list[tuple[str, int]] = [
        (token, i) for i, w in enumerate(words) for token in normalize_tokens(w.text)
    ]
    matches: list[dict[str, Any]] = []
    total = 0
    if query:
        for start in range(len(tokens) - len(query) + 1):
            if [t for t, _ in tokens[start : start + len(query)]] == query:
                total += 1
                if len(matches) < MAX_MATCHES:
                    first, last = words[tokens[start][1]], words[tokens[start + len(query) - 1][1]]
                    matched = words[tokens[start][1] : tokens[start + len(query) - 1][1] + 1]
                    matches.append(
                        {
                            "start_ms": first.start_ms,
                            "end_ms": last.end_ms,
                            "text": "".join(w.text for w in matched).strip(),
                        }
                    )
    return PerceptionResult({"matches": matches, "total": total, **_transcript_note(tl)})


def _collapse(token: str) -> str:
    return re.sub(r"(.)\1+", r"\1", token)


def is_filler(text: str) -> bool:
    """A word that is exactly one filler token, in any spelling ("Umm,", "Hmm.", "ah")."""
    tokens = normalize_tokens(text)
    return len(tokens) == 1 and _collapse(tokens[0]) in FILLER_WORDS


def _silences_note(tl: TimelineFootage, found: bool, min_ms: int) -> dict[str, Any]:
    pending = sorted(name for name, layers in tl.pending.items() if "silences" in layers)
    if pending:
        return {"pending": pending, "note": "silence detection is still running for these files"}
    if not found:
        return {
            "note": f"no silence of at least {min_ms} ms found in the range "
            "(or no audio, or silence detection failed)"
        }
    return {}


async def get_silences(
    doc: ProjectDocument, p: GetSilencesParams, pctx: PerceptionContext
) -> PerceptionResult:
    tl = _footage(doc, pctx, "get_silences", p.track_id)
    lo = p.start_ms if p.start_ms is not None else 0
    hi = p.end_ms
    silences: list[dict[str, Any]] = []
    for silence in tl.silences:
        start = max(silence.start_ms, lo)
        end = silence.end_ms if hi is None else min(silence.end_ms, hi)
        if end > start and end - start >= p.min_ms:
            silences.append({"start_ms": start, "end_ms": end})
    data: dict[str, Any] = {"silences": silences[:MAX_CUT_RANGES]}
    if len(silences) > MAX_CUT_RANGES:
        data["truncated_at_ms"] = silences[MAX_CUT_RANGES]["start_ms"]
    return PerceptionResult({**data, **_silences_note(tl, bool(silences), p.min_ms)})


async def find_fillers(
    doc: ProjectDocument, p: FindFillersParams, pctx: PerceptionContext
) -> PerceptionResult:
    tl = _footage(doc, pctx, "find_fillers", p.track_id)
    fillers = [w for w in tl.words() if is_filler(w.text)]
    return PerceptionResult(
        {
            "fillers": [_word_dict(w) for w in fillers[:MAX_CUT_RANGES]],
            "total": len(fillers),
            **_transcript_note(tl),
        }
    )


def sample_times(start_ms: int, end_ms: int, count: int) -> list[Ms]:
    if count == 1 or end_ms == start_ms:
        return [Ms(start_ms)]
    return [Ms(start_ms + round(i * (end_ms - start_ms) / (count - 1))) for i in range(count)]


def clip_at(doc: ProjectDocument, at_ms: int, track_id: TrackId | None = None) -> AnyClip | None:
    """The clip on screen at `at_ms` (the project's last instant counts as its last frame)."""
    probe = at_ms - 1 if at_ms == doc.duration_ms and at_ms > 0 else at_ms
    track = _inspect_track(doc, "clip_at", track_id)
    for clip in track.clips:
        if clip.timeline_start_ms <= probe < clip.timeline_end_ms:
            return clip
    return None


async def view_frames(
    doc: ProjectDocument, p: ViewFramesParams, pctx: PerceptionContext
) -> PerceptionResult:
    op = "view_frames"
    if pctx.frames is None:
        raise OperationError(op, "frames_unavailable", "frames are not available here")
    if pctx.view_calls_left <= 0:
        raise OperationError(
            op, "view_limit", "no view_frames calls left in this request; decide from what you have"
        )
    if p.end_ms > doc.duration_ms:
        raise OperationError(
            op,
            "outside_timeline",
            f"end_ms is after the end of the project ({doc.duration_ms} ms)",
            "end_ms",
        )
    track = _inspect_track(doc, op, p.track_id)
    pctx.view_calls_left -= 1

    frames: list[dict[str, Any]] = []
    images: list[tuple[str, bytes]] = []
    for at in sample_times(p.start_ms, p.end_ms, p.count):
        clip = clip_at(doc, at, track.id)
        if clip is None:
            frames.append({"at_ms": at, "kind": "gap"})
            continue
        source = Ms(min(clip.source_in_ms + (at - clip.timeline_start_ms), clip.source_out_ms - 1))
        try:
            jpeg = await pctx.frames.frame(clip.asset_id, source)
        except FrameUnavailable:
            try:  # the very end of a file often has no decodable frame: step back a little
                jpeg = await pctx.frames.frame(
                    clip.asset_id, Ms(max(clip.source_in_ms, source - END_RETRY_MS))
                )
            except FrameUnavailable:
                frames.append({"at_ms": at, "kind": "unavailable"})
                continue
        frames.append({"at_ms": at, "kind": "clip"})
        images.append((f"Frame at {at} ms", jpeg))
    spacing = (p.end_ms - p.start_ms) // (p.count - 1) if p.count > 1 else 0
    return PerceptionResult(
        {
            "frames": frames,
            "spacing_ms": spacing,
            "calls_left": pctx.view_calls_left,
            "note": "the images follow in the next message"
            if images
            else "no images: every sampled time is a gap or unavailable",
        },
        images,
    )


PERCEPTION_TOOLS: dict[str, PerceptionSpec] = {
    spec.name: spec
    for spec in (
        PerceptionSpec("get_transcript", GetTranscriptParams, get_transcript),
        PerceptionSpec("find_in_transcript", FindInTranscriptParams, find_in_transcript),
        PerceptionSpec("get_silences", GetSilencesParams, get_silences),
        PerceptionSpec("find_fillers", FindFillersParams, find_fillers),
        PerceptionSpec("view_frames", ViewFramesParams, view_frames, needs_vision=True),
    )
}


async def run_perception_tool(
    doc: ProjectDocument, name: str, arguments: Mapping[str, Any], pctx: PerceptionContext
) -> PerceptionResult:
    """Validate the arguments and run the tool. Raises OperationError like operations do."""
    spec = PERCEPTION_TOOLS[name]
    params = parse_params(spec, arguments)  # type: ignore[arg-type]
    return await spec.handler(doc, params, pctx)
