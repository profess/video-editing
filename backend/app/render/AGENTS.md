# app/render/

## Purpose
Turn a project document into an MP4 with FFmpeg (plan §8).

## Contents
- `compiler.py`: pure `compile_export()` -> `RenderPlan` (args, text files, duration); `timeline_segments()`; `frame_at()` (integer, round-half-up).
- `runner.py`: `run_ffmpeg()` writes text files, runs FFmpeg, parses `-progress` output, keeps the last 50 stderr lines on failure.

## How it fits in
Used by the export job in `jobs/handlers.py`. mypy strict; the compiler is unit-tested without FFmpeg, the whole path by `tests/media`.

## Gotchas
- **One `-ss/-t/-i` input per clip segment** (not per asset): reusing one decoded input out of order would buffer frames without bound.
- Segment boundaries are frame-snapped at the project fps; each segment is padded (`tpad`/`apad`) then trimmed to an exact frame/sample count so concat never drifts.
- Text goes through `textfile=` with `expansion=none`; paths in the filter graph must match `[A-Za-z0-9_./-]+` (`RenderError` otherwise).
- The font is `FONT_FILE` (DejaVu Sans from `fonts-dejavu-core` in the Docker image).
