"""Embedded DSL for test scenarios: time helpers and a fluent project builder.

    doc, ctx = (
        project()
        .clip("c1", asset=a("a1", s(15)))
        .gap(s(5))
        .clip("c2", asset=a("a2", s(20)), src=(s(2), s(12)))
        .text("t1", "Intro", at=s(0), dur=s(3))
        .build()
    )

Clips are placed one after another (after any gap); `at=` places one explicitly.
`ctx.new_id` yields "n1", "n2", ... so created ids are predictable in assertions.
"""

import itertools
from dataclasses import dataclass, field

from app.domain.document import (
    AnyTrack,
    AssetInfo,
    AudioClip,
    AudioTrack,
    OverlayTrack,
    ProjectDocument,
    ProjectSettings,
    TextItem,
    TextStyle,
    VideoClip,
    VideoTrack,
)
from app.domain.footage import (
    LAYERS,
    FootageIndex,
    LayerName,
    LayerStatus,
    Sentence,
    Shot,
    Silence,
    SilencesData,
    TranscriptData,
    Word,
)
from app.domain.types import AssetId, ClipId, Ms, TextId, TrackId
from app.operations.registry import EditContext


def ms(value: int) -> Ms:
    return Ms(value)


def s(seconds: float) -> Ms:
    """Seconds to Ms: s(10) == Ms(10000), s(0.5) == Ms(500)."""
    return Ms(round(seconds * 1000))


def mmss(text: str) -> Ms:
    """'1:02.5' -> Ms(62500)."""
    minutes, seconds = text.split(":")
    return Ms(round((int(minutes) * 60 + float(seconds)) * 1000))


def a(
    asset_id: str,
    duration: Ms,
    *,
    width: int = 1920,
    height: int = 1080,
    fps: int = 30,
    has_audio: bool = True,
    has_video: bool = True,
) -> AssetInfo:
    """An asset of the given duration (defaults: 1080p, 30 fps, with audio). With
    has_video=False it is audio only (0x0, 0 fps), as uploads of MP3/WAV files are."""
    return AssetInfo(
        id=AssetId(asset_id),
        duration_ms=duration,
        width=width if has_video else 0,
        height=height if has_video else 0,
        fps_num=fps if has_video else 0,
        fps_den=1 if has_video else 0,
        has_audio=has_audio,
        original_filename=f"{asset_id}.{'mp4' if has_video else 'm4a'}",
        has_video=has_video,
    )


@dataclass
class _TrackSpec:
    id: str
    kind: str  # "video", "audio" or "overlay"
    name: str
    locked: bool = False
    sync_lock: bool = True
    clips: list[VideoClip] = field(default_factory=list)
    texts: list[TextItem] = field(default_factory=list)
    cursor: Ms = field(default_factory=lambda: Ms(0))


@dataclass
class ProjectBuilder:
    """Starts with video track `video` (main, "Main") under overlay track `text` ("Text").
    `.clip()` adds to the current clip track (video or audio) and `.text()` to the current
    overlay track; `.video_track()` / `.audio_track()` / `.overlay_track()` append a track and
    make it current."""

    settings: ProjectSettings = field(default_factory=ProjectSettings)
    assets: dict[AssetId, AssetInfo] = field(default_factory=dict)
    tracks: list[_TrackSpec] = field(
        default_factory=lambda: [
            _TrackSpec("video", "video", "Main"),
            _TrackSpec("text", "overlay", "Text"),
        ]
    )
    current_video: str = "video"
    current_overlay: str = "text"

    def _track(self, track_id: str) -> _TrackSpec:
        return next(t for t in self.tracks if t.id == track_id)

    def asset(self, asset: AssetInfo) -> "ProjectBuilder":
        """Add an asset to the library without placing it."""
        self.assets[asset.id] = asset
        return self

    def video_track(
        self,
        track_id: str,
        *,
        name: str | None = None,
        locked: bool = False,
        sync_lock: bool = True,
        index: int | None = None,
    ) -> "ProjectBuilder":
        spec = _TrackSpec(track_id, "video", name or track_id, locked, sync_lock)
        self.tracks.insert(len(self.tracks) if index is None else index, spec)
        self.current_video = track_id
        return self

    def audio_track(
        self,
        track_id: str,
        *,
        name: str | None = None,
        locked: bool = False,
        sync_lock: bool = True,
        index: int | None = None,
    ) -> "ProjectBuilder":
        spec = _TrackSpec(track_id, "audio", name or track_id, locked, sync_lock)
        self.tracks.insert(len(self.tracks) if index is None else index, spec)
        self.current_video = track_id
        return self

    def overlay_track(
        self,
        track_id: str,
        *,
        name: str | None = None,
        locked: bool = False,
        sync_lock: bool = True,
        index: int | None = None,
    ) -> "ProjectBuilder":
        spec = _TrackSpec(track_id, "overlay", name or track_id, locked, sync_lock)
        self.tracks.insert(len(self.tracks) if index is None else index, spec)
        self.current_overlay = track_id
        return self

    def track_flags(
        self, track_id: str, *, locked: bool | None = None, sync_lock: bool | None = None
    ) -> "ProjectBuilder":
        """Change a declared track's flags (e.g. the default `video` or `text` track)."""
        spec = self._track(track_id)
        if locked is not None:
            spec.locked = locked
        if sync_lock is not None:
            spec.sync_lock = sync_lock
        return self

    def clip(
        self,
        clip_id: str,
        *,
        asset: AssetInfo,
        src: tuple[Ms, Ms] | None = None,
        at: Ms | None = None,
    ) -> "ProjectBuilder":
        self.assets[asset.id] = asset
        track = self._track(self.current_video)
        source_in, source_out = src if src is not None else (Ms(0), asset.duration_ms)
        start = track.cursor if at is None else at
        track.clips.append(
            VideoClip(
                id=ClipId(clip_id),
                asset_id=asset.id,
                timeline_start_ms=start,
                source_in_ms=source_in,
                source_out_ms=source_out,
            )
        )
        track.cursor = Ms(start + source_out - source_in)
        return self

    def gap(self, duration: Ms) -> "ProjectBuilder":
        track = self._track(self.current_video)
        track.cursor = Ms(track.cursor + duration)
        return self

    def text(
        self,
        text_id: str,
        text: str,
        *,
        at: Ms,
        dur: Ms,
        position: str = "bottom",
        **style: object,
    ) -> "ProjectBuilder":
        self._track(self.current_overlay).texts.append(
            TextItem(
                id=TextId(text_id),
                text=text,
                timeline_start_ms=at,
                duration_ms=dur,
                style=TextStyle.model_validate({"position": position, **style}),
            )
        )
        return self

    def document(self) -> ProjectDocument:
        tracks: list[AnyTrack] = []
        for spec in self.tracks:
            common = {
                "id": TrackId(spec.id),
                "name": spec.name,
                "locked": spec.locked,
                "sync_lock": spec.sync_lock,
            }
            if spec.kind == "video":
                tracks.append(VideoTrack(**common, clips=list(spec.clips)))
            elif spec.kind == "audio":
                clips = [AudioClip(**c.model_dump()) for c in spec.clips]
                tracks.append(AudioTrack(**common, clips=clips))
            else:
                tracks.append(OverlayTrack(**common, items=list(spec.texts)))
        doc = ProjectDocument(settings=self.settings, tracks=tracks)
        doc.sort()
        return doc

    def context(self) -> EditContext:
        numbers = itertools.count(1)
        return EditContext(assets=dict(self.assets), new_id=lambda: f"n{next(numbers)}")

    def build(self) -> tuple[ProjectDocument, EditContext]:
        return self.document(), self.context()


def project(*, width: int = 1920, height: int = 1080, fps: int = 60) -> ProjectBuilder:
    return ProjectBuilder(settings=ProjectSettings(width=width, height=height, fps=fps))


@dataclass
class IndexBuilder:
    """Footage index of one asset, in source time:

    index("a1").said(s(1), s(2), "hello there").silence(s(2), s(3)).shot(0, s(5), "a desk")

    `said` spreads its words evenly over the range. Layers not given are ready but empty,
    unless marked with `pending(...)`.
    """

    asset_id: str
    filename: str
    silences: list[Silence] = field(default_factory=list)
    sentences: list[Sentence] = field(default_factory=list)
    shots: list[Shot] = field(default_factory=list)
    status: dict[LayerName, LayerStatus] = field(default_factory=dict)

    def said(self, start: Ms, end: Ms, text: str) -> "IndexBuilder":
        tokens = text.split()
        step = (end - start) / len(tokens)
        words = [
            Word(
                start_ms=Ms(start + round(i * step)),
                end_ms=Ms(start + round((i + 1) * step)),
                text=f" {token}",
            )
            for i, token in enumerate(tokens)
        ]
        self.sentences.append(Sentence(start_ms=start, end_ms=end, text=text, words=words))
        return self

    def silence(self, start: Ms, end: Ms) -> "IndexBuilder":
        self.silences.append(Silence(start_ms=start, end_ms=end))
        return self

    def shot(self, start: Ms, end: Ms, caption: str | None = None) -> "IndexBuilder":
        self.shots.append(Shot(start_ms=start, end_ms=end, caption=caption))
        return self

    def pending(self, *layers: LayerName) -> "IndexBuilder":
        for layer in layers:
            self.status[layer] = "pending"
        return self

    def build(self) -> FootageIndex:
        status: dict[LayerName, LayerStatus] = {
            layer: self.status.get(layer, "ready") for layer in LAYERS
        }

        def ready(layer: LayerName) -> bool:
            return status[layer] == "ready"

        return FootageIndex(
            asset_id=AssetId(self.asset_id),
            filename=self.filename,
            silences=SilencesData(items=self.silences) if ready("silences") else None,
            transcript=TranscriptData(language="en", sentences=self.sentences)
            if ready("transcript")
            else None,
            shots=list(self.shots) if ready("shots") else None,
            status=status,
        )


def index(asset_id: str, filename: str | None = None) -> IndexBuilder:
    return IndexBuilder(asset_id, filename or f"{asset_id}.mp4")


def indexes(*builders: IndexBuilder) -> dict[AssetId, FootageIndex]:
    return {AssetId(b.asset_id): b.build() for b in builders}
