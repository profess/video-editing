"""Compile a project document into one FFmpeg command (plan §8.1). Pure: no I/O.

Structure: timeline -> segments (clips and gaps) -> per-segment video and audio chains ->
concat -> text stage -> output. Every segment boundary is snapped to a frame at the project
rate, so boundaries never drift no matter how many segments there are.

Each clip segment gets its own input (`-ss`/`-t` before `-i`) so FFmpeg seeks per segment
and never buffers decoded frames when one asset is used out of order.
"""

import re
from collections.abc import Mapping
from dataclasses import dataclass

from app.domain.document import AssetInfo, ProjectDocument, TextItem, VideoClip
from app.domain.types import AssetId

AUDIO_RATE = 48_000
_SAFE_PATH = re.compile(r"^[A-Za-z0-9_./-]+$")


class RenderError(ValueError):
    pass


@dataclass(frozen=True)
class Segment:
    start_ms: int
    end_ms: int
    clip: VideoClip | None  # None = gap (black + silence)


@dataclass(frozen=True)
class RenderPlan:
    args: list[str]  # ffmpeg arguments, without the binary
    text_files: dict[str, str]  # file name inside text_dir -> contents
    duration_ms: int
    total_frames: int


def frame_at(ms: int, fps: int) -> int:
    """Nearest frame index for a time, rounding halves up (integer maths, no floats)."""
    return (ms * fps * 2 + 1000) // 2000


def timeline_segments(doc: ProjectDocument) -> list[Segment]:
    """Clips in order with explicit gaps, extended to the project duration (text past the end)."""
    segments: list[Segment] = []
    cursor = 0
    for clip in doc.main_track.clips:
        if clip.timeline_start_ms > cursor:
            segments.append(Segment(cursor, clip.timeline_start_ms, None))
        segments.append(Segment(clip.timeline_start_ms, clip.timeline_end_ms, clip))
        cursor = clip.timeline_end_ms
    if doc.duration_ms > cursor:
        segments.append(Segment(cursor, doc.duration_ms, None))
    return segments


def _seconds(value: float) -> str:
    return f"{value:.6f}".rstrip("0").rstrip(".") or "0"


def _safe(path: str) -> str:
    if not _SAFE_PATH.match(path):
        raise RenderError(f"path {path!r} contains characters unsafe for a filter graph")
    return path


def _y_expression(position: str) -> str:
    return {"top": "h*0.08", "center": "(h-text_h)/2", "bottom": "h*0.92-text_h"}[position]


def _drawtext(item: TextItem, text_path: str, font_file: str, fps: int) -> str:
    start = frame_at(item.timeline_start_ms, fps) / fps
    end = frame_at(item.timeline_end_ms, fps) / fps
    options = [
        f"fontfile={_safe(font_file)}",
        f"textfile={_safe(text_path)}",
        "expansion=none",
        f"fontsize={item.style.font_size}",
        f"fontcolor=0x{item.style.color.lstrip('#').upper()}",
        "x=(w-text_w)/2",
        f"y={_y_expression(item.style.position)}",
    ]
    if item.style.background:
        options += ["box=1", "boxcolor=black@0.5", "boxborderw=12"]
    options.append(f"enable='gte(t,{_seconds(start)})*lt(t,{_seconds(end)})'")
    return "drawtext=" + ":".join(options)


def compile_export(
    doc: ProjectDocument,
    assets: Mapping[AssetId, AssetInfo],
    inputs: Mapping[AssetId, str],
    *,
    output: str,
    text_dir: str,
    font_file: str,
) -> RenderPlan:
    """Build the FFmpeg arguments that render `doc` to `output` (MP4, H.264 + AAC).

    Renders the main track and the text of every overlay track. Clips on other video tracks
    need compositing, which only the renderer service (plans/07 phase A) can do."""
    for track in doc.video_tracks[1:]:
        if track.clips:
            raise RenderError(
                f"multi-track export is not supported yet: track {track.name} has clips"
            )
    for audio in doc.audio_tracks:
        if audio.clips:
            raise RenderError(
                "audio tracks need the compositor renderer (EXPORT_RENDERER=compositor): "
                f"track {audio.name} has clips"
            )
    fps = doc.settings.fps
    width, height = doc.settings.width, doc.settings.height
    segments = [
        seg
        for seg in timeline_segments(doc)
        if frame_at(seg.end_ms, fps) - frame_at(seg.start_ms, fps) > 0
    ]
    if not segments:
        raise RenderError("project is empty")

    input_args: list[str] = []
    chains: list[str] = []
    concat_inputs: list[str] = []
    input_index = 0
    for n, seg in enumerate(segments):
        frames = frame_at(seg.end_ms, fps) - frame_at(seg.start_ms, fps)
        samples = (frames * AUDIO_RATE * 2 + fps) // (2 * fps)
        duration = frames / fps
        video_tail = (
            f"fps={fps},scale={width}:{height}:force_original_aspect_ratio=decrease,"
            f"pad={width}:{height}:(ow-iw)/2:(oh-ih)/2:black,setsar=1,format=yuv420p,"
            f"tpad=stop_mode=clone:stop={frames},trim=end_frame={frames},setpts=PTS-STARTPTS"
        )
        silence = (
            f"anullsrc=r={AUDIO_RATE}:cl=stereo,"
            f"aformat=sample_fmts=fltp:sample_rates={AUDIO_RATE}:channel_layouts=stereo,"
            f"atrim=end_sample={samples},asetpts=PTS-STARTPTS[a{n}]"
        )
        if seg.clip is None:
            chains.append(
                f"color=c=black:s={width}x{height}:r={fps}:d={_seconds(duration)},{video_tail}[v{n}]"
            )
            chains.append(silence)
        else:
            asset = assets.get(seg.clip.asset_id)
            path = inputs.get(seg.clip.asset_id)
            if asset is None or path is None:
                raise RenderError(f"asset {seg.clip.asset_id} is not available")
            # Read a little past the segment so frame rounding never runs out of source.
            input_args += [
                "-ss",
                _seconds(seg.clip.source_in_ms / 1000),
                "-t",
                _seconds(duration + 2 / fps),
                "-i",
                path,
            ]
            k = input_index
            input_index += 1
            chains.append(f"[{k}:v:0]setpts=PTS-STARTPTS,{video_tail}[v{n}]")
            if asset.has_audio:
                chains.append(
                    f"[{k}:a:0]asetpts=PTS-STARTPTS,aresample={AUDIO_RATE},"
                    f"aformat=sample_fmts=fltp:sample_rates={AUDIO_RATE}:channel_layouts=stereo,"
                    f"apad,atrim=end_sample={samples},asetpts=PTS-STARTPTS[a{n}]"
                )
            else:
                chains.append(silence)
        concat_inputs.append(f"[v{n}][a{n}]")

    chains.append(f"{''.join(concat_inputs)}concat=n={len(segments)}:v=1:a=1[vcat][aout]")

    text_files: dict[str, str] = {}
    drawtexts: list[str] = []
    items = [item for track in doc.overlay_tracks for item in track.items]
    for i, item in enumerate(items):
        name = f"text{i}.txt"
        text_files[name] = item.text
        drawtexts.append(_drawtext(item, f"{text_dir.rstrip('/')}/{name}", font_file, fps))
    chains.append(f"[vcat]{','.join(drawtexts) if drawtexts else 'null'}[vout]")

    total_frames = frame_at(segments[-1].end_ms, fps)
    args = [
        "-hide_banner",
        "-nostdin",
        "-loglevel",
        "error",
        *input_args,
        "-filter_complex",
        ";".join(chains),
        "-map",
        "[vout]",
        "-map",
        "[aout]",
        "-c:v",
        "libx264",
        "-preset",
        "medium",
        "-crf",
        "20",
        "-pix_fmt",
        "yuv420p",
        "-r",
        str(fps),
        "-c:a",
        "aac",
        "-b:a",
        "192k",
        "-ar",
        str(AUDIO_RATE),
        "-ac",
        "2",
        "-movflags",
        "+faststart",
        "-progress",
        "pipe:1",
        "-nostats",
        "-y",
        output,
    ]
    return RenderPlan(args, text_files, segments[-1].end_ms, total_frames)
