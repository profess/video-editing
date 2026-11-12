"""Types shared by the analyzers."""

from dataclasses import dataclass
from pathlib import Path
from typing import Literal

from pydantic import BaseModel

from app.domain.types import AssetId, Ms


class AnalysisError(Exception):
    """A layer could not be produced. The message is shown to users: no paths or secrets."""


@dataclass(frozen=True)
class AnalysisAsset:
    """What an analyzer needs to know about the asset, with a local path to its file."""

    asset_id: AssetId
    path: Path
    duration_ms: Ms
    has_audio: bool


@dataclass(frozen=True)
class LayerOutcome:
    status: Literal["ready", "skipped"]
    data: BaseModel | None = None
    reason: str | None = None

    @staticmethod
    def ready(data: BaseModel) -> "LayerOutcome":
        return LayerOutcome("ready", data)

    @staticmethod
    def skipped(reason: str) -> "LayerOutcome":
        return LayerOutcome("skipped", None, reason)


def seconds_to_ms(value: float) -> Ms:
    return Ms(round(value * 1000))
