# app/render/

## Purpose
Turn a project document into an MP4: with the FFmpeg compiler (default), or through the renderer service (`EXPORT_RENDERER=compositor`, plans/07-a2).

## Contents
- `compiler.py`: pure `compile_export()` -> `RenderPlan` (args, text files, duration); `timeline_segments()`; `frame_at()` (integer, round-half-up).
- `client.py`: `RendererClient` protocol (`start`, `status`, `cancel`), `HttpRendererClient` (httpx, 10 s timeouts), `RenderStatus`, and `RendererBusy` (409), `RendererUnavailable` (connection error or unexpected status), `RenderNotFound` (404), `RenderRejected` (400).
- `payload.py`: pure `assets_for_export(doc)` (assets of every video- and audio-track clip) and `render_payload(doc, intermediates, assets, backend_url, job_id)` (the `POST /renders` body: facts from the intermediate, intermediate URLs, the internal upload URL).
- `runner.py`: `run_ffmpeg()` writes text files, runs FFmpeg, parses `-progress` output, keeps the last 50 stderr lines on failure.

## How it fits in
Used by the export job in `jobs/handlers.py`. mypy strict; the compiler and payload are unit-tested without FFmpeg, the FFmpeg path by `tests/media`, the renderer path with a fake client by `tests/integration/test_api_export_compositor.py` and against the real service by `tests/render_service/test_parity.py`. The renderer itself is `renderer/` at the repo root.

## Gotchas
- **One `-ss/-t/-i` input per clip segment** (not per asset): reusing one decoded input out of order would buffer frames without bound.
- Segment boundaries are frame-snapped at the project fps; each segment is padded (`tpad`/`apad`) then trimmed to an exact frame/sample count so concat never drifts.
- Text goes through `textfile=` with `expansion=none`; paths in the filter graph must match `[A-Za-z0-9_./-]+` (`RenderError` otherwise).
- The compiler renders only the main track plus overlay text: it raises `RenderError` (job `render_invalid`) for clips on upper video tracks or on audio tracks ("need the compositor renderer"). A5 switches exports to the renderer and deletes it.
- The font is `FONT_FILE` (DejaVu Sans from `fonts-dejavu-core` in the Docker image).
