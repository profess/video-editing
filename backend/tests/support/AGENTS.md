# tests/support/

## Purpose
Shared test helpers (not data): the scenario DSL, domain assertions, media fixtures.

## Contents
- `dsl.py`: `ms`, `s`, `mmss` time helpers; `a()` asset builder; `project()` fluent builder (`.clip()`, `.gap()`, `.text()`, `.asset()`, `.build()`) whose context yields ids `n1`, `n2`, ... Starts with tracks `video` (main) and `text` (overlay); `.video_track(id, ...)` / `.overlay_track(id, ...)` append a track and make it current for `.clip()` / `.text()`; `.track_flags(id, locked=, sync_lock=)` changes flags.
- `dsl.py` (cont.): `index(asset_id)` footage index builder (`.said(start, end, text)` spreads words evenly, `.silence()`, `.shot(start, end, caption)`, `.pending(*layers)`) and `indexes(*builders)`.
- `fakes.py`: `FakeFrames` (frame source returning `b"<asset>@<ms>"`, records requests) and `FakeTranscriber` (fixed result or error; checks the WAV exists).
- `assertions.py`: `assert_timeline` (main + default overlay track in notation), `assert_tracks` (any tracks by id), `assert_no_overlaps` (every video track), `assert_rejected` (rule/field/op).
- `media.py`: `make_clip` / `make_audio_only` / `make_footage` (red/blue/green shots cut at 2 s and 4 s, silent at 1.0-2.2 s and 4.0-5.0 s; lavfi-generated), `video_facts`, `sample_rgb`, `assert_frame_color`, `assert_video`, `needs_ffmpeg`.

## How it fits in
Used by all test layers and by `scripts/eval_agent.py`. Tested in `tests/unit/test_domain.py`.

## Gotchas
- FFmpeg colour names follow HTML: `green` is #008000.
- FFmpeg 5.1 only writes the `rotate` tag on a stream copy, so `make_clip(rotate=...)` encodes then remuxes.
