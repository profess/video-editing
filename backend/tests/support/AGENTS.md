# tests/support/

## Purpose
Shared test helpers (not data): the scenario DSL, domain assertions, media fixtures.

## Contents
- `dsl.py`: `ms`, `s`, `mmss` time helpers; `a()` asset builder; `project()` fluent builder (`.clip()`, `.gap()`, `.text()`, `.asset()`, `.build()`) whose context yields ids `n1`, `n2`, ...
- `assertions.py`: `assert_timeline` (notation), `assert_no_overlaps`, `assert_rejected` (rule/field/op).
- `media.py`: `make_clip` / `make_audio_only` (lavfi-generated), `video_facts`, `sample_rgb`, `assert_frame_color`, `assert_video`, `needs_ffmpeg`.

## How it fits in
Used by all test layers and by `scripts/eval_agent.py`. Tested in `tests/unit/test_domain.py`.

## Gotchas
- FFmpeg colour names follow HTML: `green` is #008000.
- FFmpeg 5.1 only writes the `rotate` tag on a stream copy, so `make_clip(rotate=...)` encodes then remuxes.
