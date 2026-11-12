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
    AssetInfo,
    ProjectDocument,
    ProjectSettings,
    TextItem,
    TextStyle,
    VideoClip,
    new_document,
)
from app.domain.types import AssetId, ClipId, Ms, TextId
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
) -> AssetInfo:
    """An asset of the given duration (defaults: 1080p, 30 fps, with audio)."""
    return AssetInfo(
        id=AssetId(asset_id),
        duration_ms=duration,
        width=width,
        height=height,
        fps_num=fps,
        fps_den=1,
        has_audio=has_audio,
        original_filename=f"{asset_id}.mp4",
    )


@dataclass
class ProjectBuilder:
    settings: ProjectSettings = field(default_factory=ProjectSettings)
    assets: dict[AssetId, AssetInfo] = field(default_factory=dict)
    clips: list[VideoClip] = field(default_factory=list)
    texts: list[TextItem] = field(default_factory=list)
    cursor: Ms = field(default_factory=lambda: Ms(0))

    def asset(self, asset: AssetInfo) -> "ProjectBuilder":
        """Add an asset to the library without placing it."""
        self.assets[asset.id] = asset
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
        source_in, source_out = src if src is not None else (Ms(0), asset.duration_ms)
        start = self.cursor if at is None else at
        self.clips.append(
            VideoClip(
                id=ClipId(clip_id),
                asset_id=asset.id,
                timeline_start_ms=start,
                source_in_ms=source_in,
                source_out_ms=source_out,
            )
        )
        self.cursor = Ms(start + source_out - source_in)
        return self

    def gap(self, duration: Ms) -> "ProjectBuilder":
        self.cursor = Ms(self.cursor + duration)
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
        self.texts.append(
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
        doc = new_document(self.settings, "video", "text")
        doc.video_track.clips = list(self.clips)
        doc.text_track.items = list(self.texts)
        doc.sort()
        return doc

    def context(self) -> EditContext:
        numbers = itertools.count(1)
        return EditContext(assets=dict(self.assets), new_id=lambda: f"n{next(numbers)}")

    def build(self) -> tuple[ProjectDocument, EditContext]:
        return self.document(), self.context()


def project(*, width: int = 1920, height: int = 1080, fps: int = 60) -> ProjectBuilder:
    return ProjectBuilder(settings=ProjectSettings(width=width, height=height, fps=fps))
