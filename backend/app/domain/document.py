"""The project document: the single source of truth for a project's timeline.

Plain, serializable data. Stored as JSON in `projects.document`. Operations transform it;
the renderer reads it. See plans/01-sprint-1-backend.md §2.
"""

import math
from dataclasses import dataclass
from typing import Annotated, Literal

from pydantic import BaseModel, ConfigDict, Field, model_validator

from app.domain.types import AssetId, ClipId, Ms, TextId, TrackId

MIN_FPS = 24
MAX_FPS = 240
MAX_PIXEL_RATE = 1920 * 1080 * 240
"""Upper bound on width * height * fps for a project (plan §2.5)."""

TextPosition = Literal["top", "center", "bottom"]


class DocumentModel(BaseModel):
    """Base for document models. Fields with defaults are always present in responses, so the
    response (serialization) JSON schema marks them required; generated client types then
    don't treat e.g. `settings.fps` as optional."""

    model_config = ConfigDict(json_schema_serialization_defaults_required=True)


class ProjectSettings(DocumentModel):
    """Output settings of a project. Fixed after creation in sprint 1."""

    model_config = ConfigDict(frozen=True, json_schema_serialization_defaults_required=True)

    width: int = Field(default=1920, ge=16, le=3840)
    height: int = Field(default=1080, ge=16, le=2160)
    fps: int = Field(default=60, ge=MIN_FPS, le=MAX_FPS)

    @model_validator(mode="after")
    def _check(self) -> "ProjectSettings":
        if self.width % 2 or self.height % 2:
            raise ValueError("width and height must be even")
        if self.width * self.height * self.fps > MAX_PIXEL_RATE:
            raise ValueError(
                "settings_too_heavy: width * height * fps must be at most 1920 * 1080 * 240"
            )
        return self


class VideoClip(DocumentModel):
    """A range of a source asset placed on the video track."""

    id: ClipId
    asset_id: AssetId
    timeline_start_ms: Ms
    source_in_ms: Ms
    source_out_ms: Ms

    @property
    def duration_ms(self) -> Ms:
        return Ms(self.source_out_ms - self.source_in_ms)

    @property
    def timeline_end_ms(self) -> Ms:
        return Ms(self.timeline_start_ms + self.duration_ms)


class VideoTrack(DocumentModel):
    id: TrackId
    kind: Literal["video"] = "video"
    clips: list[VideoClip] = Field(default_factory=list)


class TextStyle(DocumentModel):
    font_size: int = Field(default=64, ge=8, le=400, description="Pixels at project height.")
    color: str = Field(default="#FFFFFF", pattern=r"^#[0-9A-Fa-f]{6}$", description="#RRGGBB")
    position: TextPosition = "bottom"
    background: bool = Field(default=False, description="Semi-transparent black box behind text.")


class TextItem(DocumentModel):
    id: TextId
    text: str
    timeline_start_ms: Ms
    duration_ms: Ms
    style: TextStyle = Field(default_factory=TextStyle)

    @property
    def timeline_end_ms(self) -> Ms:
        return Ms(self.timeline_start_ms + self.duration_ms)


class TextTrack(DocumentModel):
    id: TrackId
    kind: Literal["text"] = "text"
    items: list[TextItem] = Field(default_factory=list)


Track = Annotated[VideoTrack | TextTrack, Field(discriminator="kind")]


class ProjectDocument(DocumentModel):
    schema_version: Literal[1] = 1
    settings: ProjectSettings
    tracks: list[Track]

    # --- accessors (sprint 1: exactly one video and one text track) ---

    @property
    def video_track(self) -> VideoTrack:
        for track in self.tracks:
            if isinstance(track, VideoTrack):
                return track
        raise LookupError("document has no video track")

    @property
    def text_track(self) -> TextTrack:
        for track in self.tracks:
            if isinstance(track, TextTrack):
                return track
        raise LookupError("document has no text track")

    @property
    def min_duration_ms(self) -> Ms:
        """One frame at the project rate, rounded up: the shortest allowed clip or text."""
        return Ms(math.ceil(1000 / self.settings.fps))

    @property
    def duration_ms(self) -> Ms:
        """End of the last clip or text item; 0 for an empty project."""
        ends = [c.timeline_end_ms for c in self.video_track.clips]
        ends += [t.timeline_end_ms for t in self.text_track.items]
        return Ms(max(ends, default=0))

    def sort(self) -> None:
        """Keep clips and text items ordered by start time (then id, for stability)."""
        self.video_track.clips.sort(key=lambda c: (c.timeline_start_ms, c.id))
        self.text_track.items.sort(key=lambda t: (t.timeline_start_ms, t.id))


def new_document(
    settings: ProjectSettings, video_track_id: str, text_track_id: str
) -> ProjectDocument:
    """Create an empty document with the fixed sprint 1 tracks."""
    return ProjectDocument(
        settings=settings,
        tracks=[
            VideoTrack(id=TrackId(video_track_id)),
            TextTrack(id=TrackId(text_track_id)),
        ],
    )


@dataclass(frozen=True)
class AssetInfo:
    """What operations and the renderer need to know about an uploaded asset."""

    id: AssetId
    duration_ms: Ms
    width: int
    height: int
    fps_num: int
    fps_den: int
    has_audio: bool
    original_filename: str = ""

    @property
    def fps(self) -> float:
        return self.fps_num / self.fps_den if self.fps_den else 0.0
