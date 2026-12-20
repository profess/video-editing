# tests/support/

## Purpose
Shared test helpers (not data): the scenario DSL, domain assertions, media fixtures, and the runner for the shared operation case files (the data itself lives in `cases/operations/`).

## Contents
- `dsl.py`: `ms`, `s`, `mmss` time helpers; `a()` asset builder; `project()` fluent builder (`.clip()`, `.gap()`, `.text()`, `.asset()`, `.build()`) whose context yields ids `n1`, `n2`, ... Starts with tracks `video` (main) and `text` (overlay); `.video_track(id, ...)` / `.audio_track(id, ...)` / `.overlay_track(id, ...)` append a track and make it current for `.clip()` / `.text()`; `a(..., has_video=False)` builds an audio-only asset; `.track_flags(id, locked=, sync_lock=)` changes flags.
- `dsl.py` (cont.): `index(asset_id)` footage index builder (`.said(start, end, text)` spreads words evenly, `.silence()`, `.shot(start, end, caption)`, `.pending(*layers)`) and `indexes(*builders)`.
- `fakes.py`: `FakeFrames` (frame source returning `b"<asset>@<ms>"`, records requests), `FakeTranscriber` (fixed result or error; checks the WAV exists), and `FakeRenderer` (scripted renderer client: `busy` count, `on_start` hook, `statuses` in order; records starts and cancels).
- `cases.py`: loads and runs the shared operation case files (`cases/operations/*.json`, DECISIONS 064): builds the document and `EditContext` (ids `n1`, `n2`, ...), applies the operations in order, and checks `expect` (notation per track, layout, created ids, no overlaps) or `reject` (`op_index`, `rule`, `field`). The file format is in its docstring.
- `assertions.py`: `assert_timeline` (main + default overlay track in notation), `assert_tracks` (any tracks by id), `assert_no_overlaps` (every video and audio track), `assert_rejected` (rule/field/op).
- `media.py`: `make_clip` (BT.709, tagged; `fps` an int or a rational string like `"30000/1001"`) / `make_vfr_clip` (really variable: 30 then 15 fps) / `make_audio_only` (sine `frequency`, `amplitude`, mono or `stereo`) / `make_footage` (red/blue/green shots cut at 2 s and 4 s, silent at 1.0-2.2 s and 4.0-5.0 s; lavfi-generated), `video_facts`, `frame_count`, `sample_rgb`, `mean_volume`, and the assertions `assert_frame_color`, `assert_same_picture` (two renders, mean colour within a tolerance), `assert_mean_volume`, `assert_video`; `needs_ffmpeg`.

## How it fits in
Used by all test layers and by `scripts/eval_agent.py`. Tested in `tests/unit/test_domain.py`.

## Gotchas
- FFmpeg colour names follow HTML: `green` is #008000.
- FFmpeg 5.1 only writes the `rotate` tag on a stream copy, so `make_clip(rotate=...)` encodes then remuxes.
- Colour: `make_clip` encodes with the BT.709 matrix and tags it, like camera footage. Untagged HD is ambiguous (FFmpeg reads BT.601, Chromium BT.709; DECISIONS 021). FFmpeg 5.1's RGB conversion ignores the tag, so `sample_rgb` applies `in_color_matrix=bt709` itself for files tagged bt709.
- A mono `make_audio_only` tone plays at −3 dB per channel in exports (stereo upmix); use `stereo=True` for level checks.

- `media.py` (A4): `make_numbered_clip(path, *, rate, frames, vfr=False, size=(640, 360), audio=True)` (picture `i` shows `i` as 16 black/white bars over the top half), `read_frame_number(rgb, w, h)`, `decoded_frames_rgb(path, indices)`; tested in `tests/media/test_numbered_clip.py`.
- `make_e2e_media.py` generates numbered CFR/VFR pictures and audio-only fixtures in the shared data volume.
