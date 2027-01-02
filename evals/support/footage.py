"""The footage index of a media file, in source milliseconds (positions inside the file)."""

import re
from collections.abc import Mapping
from dataclasses import dataclass, field
from typing import Any, Literal, get_args

from evals.support.types import AssetId, Ms
from pydantic import BaseModel

LayerName = Literal[
    "silences", "transcript", "shots", "captions", "loudness", "motion", "beats", "faces"
]  # fmt: skip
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


def is_filler(text: str) -> bool:
    """Exactly one filler word, in any spelling ("Umm,", "Hmm.", "ah"), as in
    `src/footage/tokens.cpp`."""
    spelling = re.sub(r"(.)\1+", r"\1", text.strip(" .,;:!?…-\"'").lower())
    return spelling in {"um", "uh", "uhm", "ah", "er", "erm", "hm", "m", "mhm"}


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
    measured: Mapping[LayerName, dict[str, Any]] = field(default_factory=dict)
    """Loudness, motion, beats and faces, as the app stores them."""
