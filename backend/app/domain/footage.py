"""The footage index: what is in each asset (silences, speech, shots), and its timeline view.

Index data is stored per asset in **source** milliseconds (positions inside the file).
`map_to_timeline` converts it to **timeline** milliseconds for the current document, so the
agent never has to convert between the two. Pure: no I/O. See plans/03 §4.1.
"""

from collections.abc import Mapping
from dataclasses import dataclass, field
from typing import Literal, get_args

from pydantic import BaseModel

from app.domain.document import AnyClip, AudioTrack, ProjectDocument
from app.domain.types import AssetId, Ms, TrackId

LayerName = Literal["silences", "transcript", "shots", "captions"]
LayerStatus = Literal["pending", "running", "ready", "failed", "skipped"]
LAYERS: tuple[LayerName, ...] = get_args(LayerName)
"""Every layer, in the order the analyze job runs them."""


class Silence(BaseModel):
    start_ms: Ms
    end_ms: Ms


class Word(BaseModel):
    start_ms: Ms
    end_ms: Ms
    text: str
    """As the recognizer wrote it, including leading space and punctuation."""


class Sentence(BaseModel):
    """One recognizer segment: roughly a sentence or phrase, with its words."""

    start_ms: Ms
    end_ms: Ms
    text: str
    words: list[Word]


class Shot(BaseModel):
    start_ms: Ms
    end_ms: Ms
    caption: str | None = None


class SilencesData(BaseModel):
    items: list[Silence]


class TranscriptData(BaseModel):
    language: str
    sentences: list[Sentence]


class ShotsData(BaseModel):
    """Contiguous shots covering the whole asset."""

    items: list[Shot]


class CaptionsData(BaseModel):
    """One caption per shot, in shot order; None where captioning failed or was capped."""

    captions: list[str | None]


@dataclass(frozen=True)
class FootageIndex:
    """One asset's index as the agent side sees it. Layers that are not ready are None."""

    asset_id: AssetId
    filename: str
    silences: SilencesData | None
    transcript: TranscriptData | None
    shots: list[Shot] | None
    """Shots with captions merged in (caption None if captions are not ready)."""
    status: Mapping[LayerName, LayerStatus]

    def unavailable(self) -> list[LayerName]:
        """Layers still pending or running (skipped and failed are final, not 'pending')."""
        return [name for name in LAYERS if self.status.get(name, "pending") in PENDING]


PENDING: frozenset[str] = frozenset({"pending", "running"})


@dataclass(frozen=True)
class TimelineFootage:
    """The index of every clip on the timeline, in timeline ms, in timeline order."""

    silences: list[Silence] = field(default_factory=list)
    sentences: list[Sentence] = field(default_factory=list)
    shots: list[Shot] = field(default_factory=list)
    pending: dict[str, list[LayerName]] = field(default_factory=dict)
    """Filename -> layers still being indexed, for assets used on the timeline."""

    def words(self) -> list[Word]:
        return [w for s in self.sentences for w in s.words]

    @property
    def has_anything(self) -> bool:
        return bool(self.silences or self.sentences or self.shots)


def _clip_range(clip: AnyClip, start: int, end: int) -> tuple[Ms, Ms] | None:
    """Clamp a source range to the clip and convert it to timeline ms (None if outside)."""
    lo, hi = max(start, clip.source_in_ms), min(end, clip.source_out_ms)
    if hi - lo < 1:
        return None
    offset = clip.timeline_start_ms - clip.source_in_ms
    return Ms(lo + offset), Ms(hi + offset)


def _clip_words(clip: AnyClip, words: list[Word]) -> list[Word]:
    """Words whose midpoint lies inside the clip, moved to timeline ms. Each belongs to one clip;
    the times of a word that a cut runs through end at the cut, so they never lie outside the
    clip or before 0."""
    kept: list[Word] = []
    for word in words:
        if clip.source_in_ms <= (word.start_ms + word.end_ms) // 2 < clip.source_out_ms:
            mapped = _clip_range(clip, word.start_ms, word.end_ms)
            if mapped is not None:
                kept.append(Word(start_ms=mapped[0], end_ms=mapped[1], text=word.text))
    return kept


def map_to_timeline(
    doc: ProjectDocument, indexes: Mapping[AssetId, FootageIndex], track_id: TrackId | None = None
) -> TimelineFootage:
    """Project each clip's slice of its asset's index onto the timeline (plans/03 §4.1)."""
    result = TimelineFootage()
    track = doc.main_track if track_id is None else doc.track(track_id)
    if track is None or track.kind == "overlay":
        raise ValueError("footage requires an existing video or audio track")
    for clip in track.clips:  # sorted by start
        index = indexes.get(clip.asset_id)
        if index is None:
            continue
        missing = index.unavailable()
        if missing and index.filename not in result.pending:
            result.pending[index.filename] = missing
        if index.silences is not None:
            for silence in index.silences.items:
                mapped = _clip_range(clip, silence.start_ms, silence.end_ms)
                if mapped is None:
                    continue
                last = result.silences[-1] if result.silences else None
                if last is not None and last.end_ms == mapped[0]:
                    last.end_ms = mapped[1]  # touching silences across adjacent clips merge
                else:
                    result.silences.append(Silence(start_ms=mapped[0], end_ms=mapped[1]))
        if index.transcript is not None:
            for sentence in index.transcript.sentences:
                kept = _clip_words(clip, sentence.words)
                if kept:
                    result.sentences.append(
                        Sentence(
                            start_ms=kept[0].start_ms,
                            end_ms=kept[-1].end_ms,
                            text="".join(w.text for w in kept).strip(),
                            words=kept,
                        )
                    )
        if index.shots is not None and not isinstance(track, AudioTrack):
            for shot in index.shots:
                mapped = _clip_range(clip, shot.start_ms, shot.end_ms)
                if mapped is not None:
                    result.shots.append(
                        Shot(start_ms=mapped[0], end_ms=mapped[1], caption=shot.caption)
                    )
    return result
