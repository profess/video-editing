"""The footage log: the timeline's index as compact text for the system prompt (plan 03 §4.6).

Pure. Lines are in timeline order and show exact ms values, because the model must reuse them:

    [00:12.340 = 12340 → 00:15.900 = 15900] SHOT: a person at a desk talks to the camera
    [00:12.400 = 12400 → 00:14.100 = 14100] SAID: "So today we're going to"
    [00:14.100 = 14100 → 00:14.900 = 14900] SILENCE
"""

from app.domain.footage import TimelineFootage

DEFAULT_BUDGET_CHARS = 12_000
NO_INDEX = "No footage index available yet."
TRANSCRIPT_OMITTED = "Transcript omitted for length: use get_transcript or find_in_transcript."
_ORDER = {"SHOT": 0, "SAID": 1, "SILENCE": 2}


def format_ms(ms: int) -> str:
    minutes, rest = divmod(ms, 60_000)
    return f"{minutes:02d}:{rest // 1000:02d}.{rest % 1000:03d}"


def _line(start: int, end: int, body: str) -> str:
    return f"[{format_ms(start)} = {start} → {format_ms(end)} = {end}] {body}"


def _entries(tl: TimelineFootage, with_speech: bool) -> list[tuple[int, int, str]]:
    entries: list[tuple[int, int, str]] = []
    for shot in tl.shots:
        body = f"SHOT: {shot.caption}" if shot.caption else "SHOT"
        entries.append((shot.start_ms, _ORDER["SHOT"], _line(shot.start_ms, shot.end_ms, body)))
    if with_speech:
        for sentence in tl.sentences:
            body = f'SAID: "{sentence.text}"'
            entries.append(
                (sentence.start_ms, _ORDER["SAID"], _line(sentence.start_ms, sentence.end_ms, body))
            )
    for silence in tl.silences:
        entries.append(
            (
                silence.start_ms,
                _ORDER["SILENCE"],
                _line(silence.start_ms, silence.end_ms, "SILENCE"),
            )
        )
    entries.sort(key=lambda e: (e[0], e[1]))
    return entries


def _pending_lines(tl: TimelineFootage) -> list[str]:
    return [
        f"Still indexing {name}: {', '.join(layers)}" for name, layers in sorted(tl.pending.items())
    ]


def format_footage_log(tl: TimelineFootage, budget_chars: int = DEFAULT_BUDGET_CHARS) -> str:
    """Shots, speech, and silences within `budget_chars`: drop speech first (the transcript
    tools have it), then truncate."""
    pending = _pending_lines(tl)
    if not tl.has_anything:
        return "\n".join([NO_INDEX, *pending])

    lines = [line for _, _, line in _entries(tl, with_speech=True)]
    notes: list[str] = []
    if len("\n".join(lines)) > budget_chars:
        entries = _entries(tl, with_speech=False)
        lines = [line for _, _, line in entries]
        notes.append(TRANSCRIPT_OMITTED)
        if len("\n".join(lines)) > budget_chars:
            kept: list[str] = []
            used = 0
            for start, _, line in entries:
                if used + len(line) + 1 > budget_chars:
                    notes.append(
                        f"Log truncated at {format_ms(start)} = {start}: use get_transcript and "
                        "get_silences for later parts."
                    )
                    break
                kept.append(line)
                used += len(line) + 1
            lines = kept
    return "\n".join([*lines, *notes, *pending])
