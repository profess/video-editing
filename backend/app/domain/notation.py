"""Readable timeline notation (plan §2.4).

Used by test assertions and failure messages, the agent's view of a project, and logs:

    video: [c1 0s-10s a1@0s] [gap 10s-15s] [c2 15s-35s a2@0s]
    text: [t1 0s-3s "Intro" bottom]
"""

import json

from app.domain.document import ProjectDocument


def format_time(ms: int) -> str:
    """Render ms as seconds: 10000 -> '10s', 10500 -> '10.5s', 16 -> '0.016s'."""
    sign = "-" if ms < 0 else ""
    whole, frac = divmod(abs(ms), 1000)
    if frac == 0:
        return f"{sign}{whole}s"
    return f"{sign}{whole}.{frac:03d}".rstrip("0") + "s"


def format_video(doc: ProjectDocument) -> str:
    parts: list[str] = []
    cursor = 0
    for clip in doc.video_track.clips:
        if clip.timeline_start_ms > cursor:
            parts.append(f"[gap {format_time(cursor)}-{format_time(clip.timeline_start_ms)}]")
        parts.append(
            f"[{clip.id} {format_time(clip.timeline_start_ms)}-{format_time(clip.timeline_end_ms)}"
            f" {clip.asset_id}@{format_time(clip.source_in_ms)}]"
        )
        cursor = clip.timeline_end_ms
    return " ".join(parts)


def format_text(doc: ProjectDocument) -> str:
    return " ".join(
        f"[{t.id} {format_time(t.timeline_start_ms)}-{format_time(t.timeline_end_ms)}"
        f" {json.dumps(t.text, ensure_ascii=False)} {t.style.position}]"
        for t in doc.text_track.items
    )


def format_timeline(doc: ProjectDocument) -> str:
    """Two lines: the video track (with gaps) and the text track."""
    return f"video: {format_video(doc)}\ntext: {format_text(doc)}".rstrip()
