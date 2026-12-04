# renderer/

## Purpose
`@editor/renderer`: the export renderer service (plans/07-a2 §2.5, 07 G9). It runs the `compositor/` in headless Chromium (Playwright), encodes frames with WebCodecs, mixes audio with `OfflineAudioContext`, muxes with FFmpeg, and uploads the MP4 to the backend. Used when the backend's `EXPORT_RENDERER=compositor`.

## Contents
- `src/server.ts`: HTTP API on port 8300 (`POST /renders` → 202 `{render_id}`, 409 `busy`, 400 `invalid_request`/`too_long`; `GET`/`DELETE /renders/{id}`; `GET /health`), plus the page's same-origin endpoints: the page and its bundle, the DejaVu Sans font, `GET /job/{id}`, the media proxy `GET /media/{render}/{asset}/video|audio` (passes `Range` through; DECISIONS 017), `POST /upload/{id}/audio|video`, `POST /progress/{id}`, `POST /log`. Finished renders are kept 1 hour.
- `src/render.ts`: one render (`Render`): free-space check (`RENDER_MIN_FREE_BYTES`), Chromium, audio first (starts FFmpeg), video chunks piped to FFmpeg's stdin with backpressure, streamed `PUT` of the output, cancel, cleanup, `stats {seconds, peak_memory_bytes}`; failure codes `no_space`, `media_unavailable`, `decode_failed`, `encode_failed`, `ffmpeg_failed`, `upload_failed`, `page_error`, `cancelled`.
- `src/validate.ts`: pure `validateRequest(body, maxDurationMs)` (every clip's asset present with the URLs and facts it needs, `durationFrames > 0`, duration cap `RENDER_MAX_DURATION_MS`, default 10 min; DECISIONS 020).
- `src/ffmpeg.ts`: pure `codecFor(W, H, fps)` (smallest H.264 High level: 4.0, 4.2, 5.1, 5.2) and `muxArgs(...)` (Annex B on stdin + float WAV → libx264 CRF 18, BT.709 TV range, AAC 192k, `+faststart`).
- `src/pipe.ts`: `guardStream` (an error listener on FFmpeg's stdin) and `writeChunk` (write with backpressure, rejecting if FFmpeg has gone away).
- `src/memory.ts`: `PeakSampler` (samples cgroup v2 `memory.current` during a render) and `readCgroupMemory`.
- `page/index.html`, `page/main.ts`: the render page (fetches the job, loads the font, mixes and posts a 32-bit float stereo WAV, then draws `sceneAt` per frame on an `OffscreenCanvas`, encodes at 40 Mbit/s with a keyframe every `fps` frames, and posts chunks in batches of 30). `page/reader.ts`: `demux()` (mp4box, whole file) and `Reader` (frame-exact decode for one clip, re-seeks backwards or > 1 GOP ahead). `page/mp4box.d.ts`: the mp4box members used. Bundled by esbuild into `dist/page.js` (`npm run build:page`).
- `test/validate.test.ts`, `test/ffmpeg.test.ts`, `test/memory.test.ts`: vitest tables for the pure parts; `test/pipe.test.ts` writes to real child processes (one reading, one exited).
- `Dockerfile`: `mcr.microsoft.com/playwright:v1.65.0-noble` + FFmpeg + `fonts-dejavu-core`; build context is the repo root (workspaces).

## How it fits in
A compose service (`renderer`, internal port 8300, `shm_size: 1gb`, `init: true`). The backend's export job (`backend/app/jobs/handlers.py`, `render/client.py`, `render/payload.py`) posts the document plus each used asset's intermediate facts and URLs, polls status, and receives the MP4 on `PUT /internal/exports/{job}/output`. The renderer never touches storage directly (root rule 5). Parity with the FFmpeg compiler is checked by `backend/tests/render_service/test_parity.py` (`docker compose up -d renderer && docker compose run --rm backend pytest -m renderer`); speed and memory by `backend/scripts/measure_render.py`. `npm run check -w @editor/renderer` runs in CI.

## Gotchas
- **One render at a time** (409 `busy`); the backend retries for `RENDER_BUSY_WAIT_S`.
- Playwright is pinned exactly to `1.65.0` here and in `frontend/` so one Chromium build exists.
- Media are loaded **whole** into the page (no streaming yet; DECISIONS 020): long or 4K intermediates cost page memory. See the A2 results for measured peaks.
- Colour: Chromium reads untagged H.264 as BT.709 (FFmpeg reads it as BT.601), and its BT.709 → RGB conversion (libyuv) darkens fully saturated blue by up to ~12 levels (DECISIONS 021, 022).
- WebCodecs' H.264 carries TV-range values although its VUI says full range; `muxArgs`' `scale=in_range=pc:out_range=tv` is effectively a pass-through in FFmpeg 6.1 (checked 2026-12-04). The parity test guards this; re-check colours if the FFmpeg version changes.
- `stats.peak_memory_bytes` is the container's highest `memory.current` during the render (page cache and `/dev/shm` included); `memory.peak` is container-lifetime and not resettable on Docker Desktop's 6.10 kernel.
- If FFmpeg dies mid-render (e.g. OOM-killed), its stdin raises EPIPE. Before 2026-12-04 that was an unhandled 'error' event that **crashed the whole service**; now the render fails with `ffmpeg_failed` ("killed by SIGKILL; out of memory?") and the service keeps running.
- The page talks only to its own origin; Chromium runs with web security on.
