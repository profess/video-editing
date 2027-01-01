"""Readable timeline notation (plan 01 §2.4, 07-a1 §4.7).

Used by test assertions and failure messages, the agent's view of a project, and logs. One
line per track, in stacking order, labeled with the track id:

    video: [c1 0s-10s a1@0s] [gap 10s-15s] [c2 15s-35s a2@0s]
    text: [t1 0s-3s "Intro" bottom]
"""

import json

from evals.support.document import AnyTrack, ClipTrack, OverlayTrack, ProjectDocument


def format_time(ms: int) -> str:
    """Render ms as seconds: 10000 -> '10s', 10500 -> '10.5s', 16 -> '0.016s'."""
    sign = "-" if ms < 0 else ""
    whole, frac = divmod(abs(ms), 1000)
    if frac == 0:
        return f"{sign}{whole}s"
    return f"{sign}{whole}.{frac:03d}".rstrip("0") + "s"


def _format_clips(track: ClipTrack) -> str:
    parts: list[str] = []
    cursor = 0
    for clip in track.clips:
        if clip.timeline_start_ms > cursor:
            parts.append(f"[gap {format_time(cursor)}-{format_time(clip.timeline_start_ms)}]")
        speed = f" {clip.speed_percent}%" if clip.speed_percent != 100 else ""
        parts.append(
            f"[{clip.id} {format_time(clip.timeline_start_ms)}-{format_time(clip.timeline_end_ms)}"
            f" {clip.asset_id}@{format_time(clip.source_in_ms)}{speed}]"
        )
        cursor = clip.timeline_end_ms
    return " ".join(parts)


def _format_items(track: OverlayTrack) -> str:
    """The shapes, and then the texts that lie over them."""
    shapes = [
        f"[{t.id} {format_time(t.timeline_start_ms)}-{format_time(t.timeline_end_ms)} {t.shape}]"
        for t in track.shapes or []
    ]
    return " ".join(
        shapes
        + [
            f"[{t.id} {format_time(t.timeline_start_ms)}-{format_time(t.timeline_end_ms)}"
            f" {json.dumps(t.text, ensure_ascii=False)} {t.style.position}]"
            for t in track.items
        ]
    )


def format_track(track: AnyTrack) -> str:
    """A video or audio track with its gaps, or an overlay track's items."""
    return _format_items(track) if isinstance(track, OverlayTrack) else _format_clips(track)


def format_video(doc: ProjectDocument) -> str:
    """The main track."""
    return format_track(doc.main_track)


def format_text(doc: ProjectDocument) -> str:
    """The default (topmost) overlay track; empty if there is none."""
    overlay = doc.default_overlay_track
    return format_track(overlay) if overlay is not None else ""


def format_timeline(doc: ProjectDocument) -> str:
    """One line per track in stacking order: `<track id>: <items>`."""
    return "\n".join(f"{t.id}: {_format_short(t)}".rstrip() for t in doc.tracks)


def _format_short(track: AnyTrack) -> str:
    """Hundreds of captions as one entry."""
    if not isinstance(track, OverlayTrack) or not track.captions or not track.items:
        return format_track(track)
    count = len(track.items)
    start = format_time(track.items[0].timeline_start_ms)
    end = format_time(max(t.timeline_end_ms for t in track.items))
    return f"[{count} caption{'s' if count > 1 else ''} {start}-{end}]"
