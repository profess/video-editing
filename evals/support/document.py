"""The project document as the app writes it (src/document/document.hpp), for building and reading
evaluation projects."""

import math
from dataclasses import dataclass
from typing import Annotated, Literal

from evals.support.types import AssetId, ClipId, Ms, TextId, TrackId
from pydantic import BaseModel, ConfigDict, Field, model_validator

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
    """Output settings of a project."""

    model_config = ConfigDict(frozen=True, json_schema_serialization_defaults_required=True)

    width: int = Field(default=1920, ge=16, le=3840)
    height: int = Field(default=1080, ge=16, le=3840)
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


class TimePoint(DocumentModel):
    """What a clip shows at a moment, counted from its start."""

    at_ms: Ms
    source_ms: Ms
    jump: bool | None = None


class Retime(DocumentModel):
    """The speed of a clip, and its length on the timeline."""

    speed_percent: int = Field(ge=10, le=1600)
    duration_ms: Ms
    points: list[TimePoint] | None = None


class Keyframe(DocumentModel):
    """Clips: source time. Texts and shapes: from their start."""

    at_ms: Ms
    value: int
    easing: Literal["linear", "ease_in", "ease_out", "ease_in_out", "hold"] = "linear"


def _bounced(t: float) -> float:
    for end, middle, lowest in ((1, 0, 0), (2, 1.5, 0.75), (2.5, 2.25, 0.9375)):
        if t < end / 2.75:
            return 7.5625 * (t - middle / 2.75) ** 2 + lowest
    return 7.5625 * (t - 2.625 / 2.75) ** 2 + 0.984375


class Animation(DocumentModel):
    property: str
    keyframes: list[Keyframe]

    def value_at(self, at_ms: float) -> float:
        after = next((k for k in self.keyframes if k.at_ms > at_ms), None)
        if after is None:
            return self.keyframes[-1].value
        if after is self.keyframes[0]:
            return after.value
        before = self.keyframes[self.keyframes.index(after) - 1]
        t = (at_ms - before.at_ms) / (after.at_ms - before.at_ms)
        left = t - 1
        eased = {
            "overshoot": 1 + 2.70158 * left**3 + 1.70158 * left**2,
            "bounce": _bounced(t),
            "linear": t,
            "ease_in": t * t,
            "ease_out": 1 - (1 - t) ** 2,
            "ease_in_out": 3 * t * t - 2 * t**3,
            "hold": 0.0,
        }[before.easing]
        return before.value + (after.value - before.value) * eased


def animated(item: "MediaClip | TextItem | ShapeItem", name: str) -> Animation | None:
    return next((a for a in item.animations or [] if a.property == name), None)


class TransitionIn(DocumentModel):
    """What was asked for; the app plays it only right behind another clip."""

    type: Literal[
        "dissolve", "dip_to_black", "dip_to_white", "crossfade", "wipe", "clock_wipe",
        "barn_doors", "iris", "blinds", "noise_wipe", "push", "slide", "whip", "zoom_in",
        "zoom_out", "spin", "dip_to_color", "film_dissolve", "flash", "blur_dissolve",
        "glitch_cut",
    ]  # fmt: skip
    duration_ms: Ms
    # Absent at the usual value (src/document/transition_kinds.cpp).
    angle_degrees: int | None = None
    color: str | None = None
    easing: str | None = None


class AreaPlace(DocumentModel):
    """In thousandths of the file's picture; x and y are the middle."""

    at_ms: Ms
    x: int
    y: int
    width: int
    height: int


class MaskArea(DocumentModel):
    shape: Literal["rectangle", "ellipse", "person"]
    places: list[AreaPlace] = []
    """None for a person."""
    corner_percent: int | None = None
    rotation_degrees: int | None = None


class SearchedRange(DocumentModel):
    start_ms: Ms
    end_ms: Ms


class Mask(DocumentModel):
    """A part of a picture (src/document/masks.cpp). Usual values are absent."""

    areas: list[MaskArea]
    feather_percent: int | None = None
    inverted: bool | None = None
    searched: SearchedRange | None = None


class Effect(DocumentModel):
    """Something done to a clip's picture. Usual values are absent (src/document/effects.cpp)."""

    type: Literal[
        "exposure", "tint", "highlights", "shadows", "vibrance", "fade", "colorize", "split_tone",
        "keep_color", "invert", "posterize", "blur", "motion_blur", "zoom_blur", "sharpen", "glow",
        "vignette", "grain", "pixelate", "mirror", "rgb_split", "scan_lines", "glitch", "edges",
        "wave", "chroma_key", "luma_key",
    ]  # fmt: skip
    enabled: bool | None = None
    amount_percent: int | None = None
    size_percent: int | None = None
    angle_degrees: int | None = None
    hue_degrees: int | None = None
    mask: Mask | None = None
    amount_keyframes: list[Keyframe] | None = None


class SoundEffect(DocumentModel):
    """Something done to a clip's sound. Usual values are absent (document/sound_effects.cpp)."""

    type: Literal[
        "reduce_noise", "remove_hum", "high_pass", "low_pass", "bass", "presence", "treble",
        "deess", "compress", "gate", "echo", "room", "telephone", "pitch",
    ]  # fmt: skip
    enabled: bool | None = None
    amount_percent: int | None = None
    frequency_hz: int | None = None
    time_ms: Ms | None = None
    semitones: int | None = None


class Processing(DocumentModel):
    """Files to make from the original. Absent fields: nothing."""

    stabilise_percent: int | None = None
    picture_noise_percent: int | None = None
    deinterlace: bool | None = None
    smooth_motion: bool | None = None
    isolate_voice_percent: int | None = None


class MediaClip(DocumentModel):
    """A range of a source asset placed on a video or audio track (07 §3)."""

    id: ClipId
    asset_id: AssetId
    timeline_start_ms: Ms
    source_in_ms: Ms
    source_out_ms: Ms
    retime: Retime | None = None
    volume_percent: int | None = None
    muted: bool | None = None
    fade_in_ms: Ms | None = None
    fade_out_ms: Ms | None = None
    pan_percent: int | None = None
    channels: Literal["stereo", "left", "right", "mono", "swapped"] | None = None
    opacity_percent: int | None = None
    scale_percent: int | None = None
    x_percent: int | None = None
    y_percent: int | None = None
    rotation_degrees: int | None = None
    fit: Literal["contain", "cover", "stretch"] | None = None
    brightness_percent: int | None = None
    contrast_percent: int | None = None
    saturation_percent: int | None = None
    warmth_percent: int | None = None
    shake_percent: int | None = None
    flip_x: bool | None = None
    flip_y: bool | None = None
    disabled: bool | None = None
    effects: list[Effect] | None = None
    sound_effects: list[SoundEffect] | None = None
    mask: Mask | None = None
    transition_in: TransitionIn | None = None
    animations: list[Animation] | None = None
    processing: Processing | None = None

    @property
    def speed_percent(self) -> int:
        return self.retime.speed_percent if self.retime else 100

    @property
    def duration_ms(self) -> Ms:
        if self.retime:
            return self.retime.duration_ms
        return Ms(self.source_out_ms - self.source_in_ms)

    @property
    def timeline_end_ms(self) -> Ms:
        return Ms(self.timeline_start_ms + self.duration_ms)


class VideoClip(MediaClip):
    """A clip on a video track: its picture (and its sound, if the asset has audio)."""


class AudioClip(MediaClip):
    """A clip on an audio track: only the asset's sound plays (plans/07-a2)."""


class SoundTrackBase(TrackBase):
    """What tracks with sound share. Absent at the usual value."""

    volume_percent: int | None = None
    pan_percent: int | None = None
    duck_percent: int | None = None


class VideoTrack(SoundTrackBase):
    kind: Literal["video"] = "video"
    hidden: bool = Field(default=False, description="Hide the picture.")
    muted: bool = Field(default=False, description="Silence source audio.")
    clips: list[VideoClip] = Field(default_factory=list)


class AudioTrack(SoundTrackBase):
    """Mixed into the output; its position in the track list doesn't matter (plans/07-a2)."""

    kind: Literal["audio"] = "audio"
    muted: bool = Field(default=False, description="Silence the track.")
    clips: list[AudioClip] = Field(default_factory=list)


class TextStyle(DocumentModel):
    font_size: int = Field(default=64, ge=8, le=400, description="Pixels at project height.")
    color: str = Field(default="#FFFFFF", pattern=r"^#[0-9A-Fa-f]{6}$", description="#RRGGBB")
    position: TextPosition = "bottom"
    background: bool = Field(default=False, description="Semi-transparent black box behind text.")
    # Absent at the usual value (src/document/text_style.cpp).
    font: str | None = None
    bold: bool | None = None
    italic: bool | None = None
    align: Literal["left", "center", "right"] | None = None
    x_percent: int | None = None
    y_percent: int | None = None
    width_percent: int | None = None
    rotation_degrees: int | None = None
    letter_spacing_percent: int | None = None
    line_spacing_percent: int | None = None
    uppercase: bool | None = None
    outline_percent: int | None = None
    outline_color: str | None = None
    shadow_percent: int | None = None
    box_color: str | None = None
    box_opacity_percent: int | None = None
    box_corner_percent: int | None = None
    highlight_color: str | None = None
    highlight_box_color: str | None = None
    enter: Literal["none", "fade", "pop", "rise", "type", "words"] | None = None
    leave: Literal["none", "fade", "pop", "rise"] | None = None


class WordTime(DocumentModel):
    """When a word of a caption is said, from the start of the text."""

    start_ms: Ms
    end_ms: Ms


class TextItem(DocumentModel):
    """A text overlay. `kind` discriminates overlay items once a second item kind exists (G18)."""

    kind: Literal["text"] = "text"
    id: TextId
    text: str
    timeline_start_ms: Ms
    duration_ms: Ms
    style: TextStyle = Field(default_factory=TextStyle)
    animations: list[Animation] | None = None
    words: list[WordTime] | None = None

    @property
    def timeline_end_ms(self) -> Ms:
        return Ms(self.timeline_start_ms + self.duration_ms)


class ShapeStyle(DocumentModel):
    """Absent at the usual value (src/document/shapes.cpp)."""

    x_percent: float | None = None
    y_percent: float | None = None
    width_percent: float | None = None
    height_percent: float | None = None
    rotation_degrees: int | None = None
    opacity_percent: int | None = None
    color: str | None = None
    second_color: str | None = None
    gradient_degrees: int | None = None
    corner_percent: int | None = None
    outline_percent: float | None = None
    outline_color: str | None = None
    filled: bool | None = None
    reveal: Literal["none", "right", "left", "down", "up"] | None = None


class ShapeItem(DocumentModel):
    id: str
    shape: Literal["rectangle", "ellipse", "triangle", "star", "arrow"]
    timeline_start_ms: Ms
    duration_ms: Ms
    style: ShapeStyle = Field(default_factory=ShapeStyle)
    animations: list[Animation] | None = None

    @property
    def timeline_end_ms(self) -> Ms:
        return Ms(self.timeline_start_ms + self.duration_ms)


class OverlayTrack(TrackBase):
    """Items drawn over the tracks below it. The shapes lie below the texts."""

    kind: Literal["overlay"] = "overlay"
    hidden: bool = Field(default=False, description="Hide the overlays.")
    items: list[TextItem] = Field(default_factory=list)
    shapes: list[ShapeItem] | None = None
    captions: bool | None = Field(default=None, description="This track holds the spoken words.")


Track = Annotated[VideoTrack | AudioTrack | OverlayTrack, Field(discriminator="kind")]
ClipTrack = VideoTrack | AudioTrack
AnyClip = VideoClip | AudioClip
AnyTrack = VideoTrack | AudioTrack | OverlayTrack


class ProjectSound(DocumentModel):
    volume_percent: int | None = None


class ProjectDocument(DocumentModel):
    """Schema v2 (plans/07-a1). Older stored documents are upgraded by Alembic 0003."""

    schema_version: Literal[2] = 2
    settings: ProjectSettings
    tracks: list[Track]
    sound: ProjectSound | None = None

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
        """The last (topmost) overlay track but for that of the captions: where `add_text` without
        `track_id` goes."""
        overlays = [track for track in self.overlay_tracks if not track.captions]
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
        """One frame at the project rate, rounded up: the shortest allowed item."""
        return Ms(math.ceil(1000 / self.settings.fps))

    @property
    def duration_ms(self) -> Ms:
        """End of the last clip or item on any track; 0 for an empty project."""
        ends = [c.timeline_end_ms for t in self.clip_tracks for c in t.clips]
        ends += [i.timeline_end_ms for t in self.overlay_tracks for i in t.items]
        ends += [i.timeline_end_ms for t in self.overlay_tracks for i in t.shapes or []]
        return Ms(max(ends, default=0))

    def sort(self) -> None:
        """Keep each track's clips and items ordered by start time (then id, for stability)."""
        for track in self.tracks:
            if isinstance(track, OverlayTrack):
                track.items.sort(key=lambda t: (t.timeline_start_ms, t.id))
                if track.shapes:
                    track.shapes.sort(key=lambda t: (t.timeline_start_ms, t.id))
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
    is_still: bool = False
    """A picture. Its clips can be longer than `duration_ms` and begin before 0."""
    transparent_permille: int = 0

    @property
    def fps(self) -> float:
        return self.fps_num / self.fps_den if self.fps_den else 0.0
