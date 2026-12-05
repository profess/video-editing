"""The project document: the single source of truth for a project's timeline.

Plain, serializable data. Stored as JSON in `projects.document`. Operations transform it;
the renderer reads it. See plans/completed/01-sprint-1-backend.md §2.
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


class TrackBase(DocumentModel):
    """Fields shared by every track. `tracks` order is the visual stacking order, bottom to top."""

    id: TrackId
    name: str = Field(min_length=1, max_length=64)
    locked: bool = Field(default=False, description="No operation may change this track's items.")
    sync_lock: bool = Field(
        default=True, description="Moves with ripple edits made on other tracks."
    )


class MediaClip(DocumentModel):
    """A range of a source asset placed on a video or audio track (07 §3)."""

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


class VideoClip(MediaClip):
    """A clip on a video track: its picture (and its sound, if the asset has audio)."""


class AudioClip(MediaClip):
    """A clip on an audio track: only the asset's sound plays (plans/07-a2)."""


class VideoTrack(TrackBase):
    kind: Literal["video"] = "video"
    hidden: bool = Field(default=False, description="Hide the picture.")
    muted: bool = Field(default=False, description="Silence source audio.")
    clips: list[VideoClip] = Field(default_factory=list)


class AudioTrack(TrackBase):
    """Mixed into the output; its position in the track list doesn't matter (plans/07-a2)."""

    kind: Literal["audio"] = "audio"
    muted: bool = Field(default=False, description="Silence the track.")
    clips: list[AudioClip] = Field(default_factory=list)


class TextStyle(DocumentModel):
    font_size: int = Field(default=64, ge=8, le=400, description="Pixels at project height.")
    color: str = Field(default="#FFFFFF", pattern=r"^#[0-9A-Fa-f]{6}$", description="#RRGGBB")
    position: TextPosition = "bottom"
    background: bool = Field(default=False, description="Semi-transparent black box behind text.")


class TextItem(DocumentModel):
    """A text overlay. `kind` discriminates overlay items once a second item kind exists (G18)."""

    kind: Literal["text"] = "text"
    id: TextId
    text: str
    timeline_start_ms: Ms
    duration_ms: Ms
    style: TextStyle = Field(default_factory=TextStyle)

    @property
    def timeline_end_ms(self) -> Ms:
        return Ms(self.timeline_start_ms + self.duration_ms)


class OverlayTrack(TrackBase):
    """Items drawn over the tracks below it: text now; shapes, stickers, captions later."""

    kind: Literal["overlay"] = "overlay"
    hidden: bool = Field(default=False, description="Hide the overlays.")
    items: list[TextItem] = Field(default_factory=list)


Track = Annotated[VideoTrack | AudioTrack | OverlayTrack, Field(discriminator="kind")]
ClipTrack = VideoTrack | AudioTrack
AnyClip = VideoClip | AudioClip
AnyTrack = VideoTrack | AudioTrack | OverlayTrack


class ProjectDocument(DocumentModel):
    """Schema v2 (plans/07-a1). Older stored documents are upgraded by Alembic 0003."""

    schema_version: Literal[2] = 2
    settings: ProjectSettings
    tracks: list[Track]

    # --- accessors ---

    @property
    def video_tracks(self) -> list[VideoTrack]:
        return [t for t in self.tracks if isinstance(t, VideoTrack)]

    @property
    def audio_tracks(self) -> list[AudioTrack]:
        return [t for t in self.tracks if isinstance(t, AudioTrack)]

    @property
    def clip_tracks(self) -> list[ClipTrack]:
        """Video and audio tracks, in list order."""
        return [t for t in self.tracks if isinstance(t, VideoTrack | AudioTrack)]

    @property
    def overlay_tracks(self) -> list[OverlayTrack]:
        return [t for t in self.tracks if isinstance(t, OverlayTrack)]

    @property
    def main_track(self) -> VideoTrack:
        """The first video track in list order (the bottom one). Operations that omit
        `track_id` place clips here."""
        for track in self.tracks:
            if isinstance(track, VideoTrack):
                return track
        raise LookupError("document has no video track")

    @property
    def default_overlay_track(self) -> OverlayTrack | None:
        """The last (topmost) overlay track: where `add_text` without `track_id` goes."""
        overlays = self.overlay_tracks
        return overlays[-1] if overlays else None

    def track(self, track_id: str) -> AnyTrack | None:
        return next((t for t in self.tracks if t.id == track_id), None)

    def clip_track(self, clip_id: str) -> tuple[ClipTrack, AnyClip] | None:
        for track in self.clip_tracks:
            for clip in track.clips:
                if clip.id == clip_id:
                    return track, clip
        return None

    def text_track_of(self, text_id: str) -> tuple[OverlayTrack, TextItem] | None:
        for track in self.overlay_tracks:
            for item in track.items:
                if item.id == text_id:
                    return track, item
        return None

    @property
    def min_duration_ms(self) -> Ms:
        """One frame at the project rate, rounded up: the shortest allowed clip or text."""
        return Ms(math.ceil(1000 / self.settings.fps))

    @property
    def duration_ms(self) -> Ms:
        """End of the last clip or item on any track; 0 for an empty project."""
        ends = [c.timeline_end_ms for t in self.clip_tracks for c in t.clips]
        ends += [i.timeline_end_ms for t in self.overlay_tracks for i in t.items]
        return Ms(max(ends, default=0))

    def sort(self) -> None:
        """Keep each track's clips and items ordered by start time (then id, for stability)."""
        for track in self.tracks:
            if isinstance(track, OverlayTrack):
                track.items.sort(key=lambda t: (t.timeline_start_ms, t.id))
            else:
                track.clips.sort(key=lambda c: (c.timeline_start_ms, c.id))


def new_document(
    settings: ProjectSettings, main_track_id: str, overlay_track_id: str
) -> ProjectDocument:
    """Create an empty document: video track "Main" under overlay track "Text"."""
    return ProjectDocument(
        settings=settings,
        tracks=[
            VideoTrack(id=TrackId(main_track_id), name="Main"),
            OverlayTrack(id=TrackId(overlay_track_id), name="Text"),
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
    has_video: bool = True
    """False for audio-only assets (plans/07-a2): they may only go on audio tracks."""

    @property
    def fps(self) -> float:
        return self.fps_num / self.fps_den if self.fps_den else 0.0
