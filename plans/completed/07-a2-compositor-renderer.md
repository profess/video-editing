# 07-a2: Compositor package, renderer service, audio tracks

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | See legacy narrative below and [phase tracker](../07-execution.md#6-tracker); no review revision is recorded. |
| blocked_by | none |
| next_action | none; retain any accepted limitations documented below. |

Status: **implemented, done 2026-12-04** (spec goldfish-tested 2026-12-01, decisions confirmed by the user 2026-12-01). Results: [results/07-a2-compositor-renderer-2026-12-04.md](../results/07-a2-compositor-renderer-2026-12-04.md). Divergences found while finishing are marked *(2026-12-04)* below; DECISIONS 021-022 (confirmed by the user 2026-12-04). Step A2 of [07-execution.md](../07-execution.md), built after A3. Architecture: [07-foundations.md](../07-foundations.md) §2-§5, §7, decisions G7, G9, G10, G11b. Phase 0: [results/headless-export-spike-2026-11-12.md](../results/headless-export-spike-2026-11-12.md) ("Chosen combination", "Lessons for phase A"). Intermediates: [07-a3-media-layers.md](07-a3-media-layers.md) §2.1 (alignment contract). Reasoning for each decision: [DECISIONS.md](../../DECISIONS.md) 014-020. **This spec supersedes** 07-foundations §5's renderer API sketch (`assets: {id: intermediate_url}`) and §4's "`npm run gen:api` also writes `capabilities.json`" (here: `gen:capabilities`).

Read first: root [AGENTS.md](../../AGENTS.md); [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/domain/`, `operations/`, `render/`, `jobs/`, `api/`, `media/`, `services/`, `db/` AGENTS.md, `backend/alembic/AGENTS.md`, `backend/tests/AGENTS.md`, `backend/tests/support/AGENTS.md`; [frontend/AGENTS.md](../../frontend/AGENTS.md), `frontend/src/shared/AGENTS.md`, `frontend/src/features/library/AGENTS.md`; `spikes/headless-export/README.md` and its `page/render.js`, `page/lib.js` (the `Reader` and encoder loop reused here).

## 1. Problem

Exports come from `render/compiler.py`, an FFmpeg filter graph that concatenates main-track segments and draws text with `drawtext`. It cannot layer video tracks, mix audio tracks, or share code with the preview. Phase 0 proved a TypeScript Canvas compositor in headless Chromium makes frame-exact, A/V-synced exports from browser-decodable intermediates (built by A3). A2 is the **thinnest end-to-end slice** of that path:

- a shared `compositor/` package (`sceneAt`, `draw`, `audioPlan`) for plain layers and text;
- a `renderer/` service that runs it in headless Chromium and produces the MP4;
- the export job calling it **behind a setting** (the FFmpeg compiler stays the default until A5);
- **audio tracks** and **audio-only uploads** (music, voice-over);
- a `/capabilities` skeleton and a two-way contract test.

## 2. Technical plan

### 2.1 Document and operations: audio tracks

- `MediaClip` base (today's `VideoClip` fields and properties); `VideoClip(MediaClip)` and `AudioClip(MediaClip)` add nothing yet. `AudioTrack(TrackBase)`: `kind: Literal["audio"] = "audio"`, `clips: list[AudioClip]`. `Track` = `VideoTrack | AudioTrack | OverlayTrack` discriminated by `kind`. Additive (G17): no `schema_version` bump, no migration. `muted`, `transitions` (07 §3) come later, additively.
- Type aliases: `ClipTrack = VideoTrack | AudioTrack`; `AnyClip = VideoClip | AudioClip`.
- Accessors: `audio_tracks`, `clip_tracks` (video + audio, list order); `duration_ms` covers audio clips; `clip_track(clip_id)` searches video and audio tracks.
- **Every `clips`/`items` branch switches on `kind`** (today several use `isinstance(track, VideoTrack)` else `items`): `ProjectDocument.sort()`, `invariants.validate_document`, `notation.format_track`, `operations/common.ripple`, `tracks.delete_track`, `placement.make_room`, `check_overlap`. Clips are created with the class of the track they land on: `split_clip` and `remove_ranges` use `clip.model_copy(update=…)`; `add_clip` builds `VideoClip` or `AudioClip` from the target track's kind.
- **Rules:**
  - `add_clip(track_id=<audio track>)`: the asset needs audio (`asset_has_no_audio`). A video asset with sound is allowed (only its sound plays).
  - `add_clip` onto a video track: the asset needs video (`asset_has_no_video`).
  - `move_clip(track_id=…)`: same kind only (`track_kind_mismatch`).
  - `trim_clip`, `split_clip`, `delete_clip`: work on audio clips.
  - **Ripple (sync-lock):** audio tracks shift like video tracks (G4); an audio clip blocks a negative ripple exactly like a video clip (`ripple_blocked`); locked audio tracks never move.
  - `remove_ranges` without `track_id` cuts the main track plus every unlocked sync-locked **video and audio** track; `remove_ranges(track_id=<audio track>)` cuts only that track.
  - `add_track(kind="audio")`: default name "Audio N"; default position = end of the list.
  - **Invariants:** audio tracks get the video-track checks (sorted, no overlap, min duration, asset known, `source_out ≤ duration`) plus "asset has audio"; video clips get "asset has video".
- The agent's tools are unchanged except `asset_view` gains `has_video`; track operations stay `agent=False` until A5.

### 2.2 Audio-only assets

- `parse_probe` accepts an audio stream without a video stream: `width = height = fps_num = fps_den = 0`, `has_audio = True`, `has_video = False`. Neither stream → `UnsupportedMedia("file has no video or audio stream")`. `ProbeResult.has_video`.
- `assets.has_video` column (Alembic 0005, server default true); `AssetInfo.has_video`, `AssetOut.has_video`.
- **Media layers (A3):** proxy = `media/{id}/proxy.m4a` with `-vn -c:a aac -b:a 128k -ac 2 -ar 48000 -movflags +faststart` (`ProxyData.width = height = 0`, served as `audio/mp4`); intermediate = WAV only (`IntermediateData.video_key = None`, `width = height = fps_num = fps_den = frame_count = 0`). `GET /intermediate/video` for it → 404 `no_video`. `proxy_size`/`gop` are never called for audio-only assets.
- **Index:** `silences`, `transcript` run; `shots`, `captions` → `skipped` ("no video").
- **Frontend (minimal):** regenerated types (`AudioTrack`, `has_video`); test builders and MSW include `has_video`; the library lists audio-only assets with a music icon instead of a thumbnail; dragging one onto the (video) timeline gets the backend's `asset_has_no_video` error toast. *(2026-12-04: `reportEditError` turns that rule into a plain-language toast, "Audio-only files can’t go on the video track.", because the backend's "place it on an audio track" isn't possible in the UI yet.)* Placing them on audio tracks comes with A5's timeline.
- `tests/media/test_export_end_to_end.py::test_upload_rejects_non_video` (an `.m4a` → 415) is replaced by `test_upload_rejects_files_without_media` (a text file → 415) and `test_upload_accepts_audio_only` (`.m4a` → 201, `has_video: false`).

### 2.3 Default FFmpeg export and audio tracks

The FFmpeg compiler ignores audio tracks. It now **raises** `RenderError("audio tracks need the compositor renderer (EXPORT_RENDERER=compositor)")` when any audio track has clips, as it already does for clips on upper video tracks (job fails `render_invalid`).

### 2.4 The compositor package (`compositor/`)

Pure TypeScript, no framework, used by the renderer now and the editor in A4.

**Types.** `compositor/src/schema.d.ts` is generated from the backend OpenAPI (`npm run gen:types`, openapi-typescript, `--default-non-nullable=false`); `src/types.ts` re-exports `type ProjectDocument = components['schemas']['ProjectDocument']`, track and item types. `AssetFacts = {rate_num, rate_den, frame_count, width, height, has_video, has_audio}` keyed by asset id (from the render payload; `width/height` are the **intermediate's**). A clip whose asset is missing from the facts → `CompositorError` (the renderer turns it into 400).

**Integer rounding.** `roundHalfUp(a, b) = floor((2a + b) / (2b))` for non-negative integers; every formula below uses it, never floating `Math.round`.

- `frameAt(ms, fps) = roundHalfUp(ms·fps, 1000)` (same as `render/compiler.frame_at` and `frontend/src/shared/lib/time.frameAt`).
- `endMs(doc)` = max over all clips (`timeline_start_ms + source_out_ms − source_in_ms`) and text items (`timeline_start_ms + duration_ms`) on all tracks, or 0 (Python `duration_ms` is a property and is not serialized).
- `durationFrames(doc) = frameAt(endMs(doc), fps)`.

**`sceneAt(doc, n, facts) -> Layer[]`** (output frame `n`): walk `doc.tracks` **once in list order** (bottom to top):
- video track → its clip with `F0 ≤ n < F1`, where `F0 = frameAt(timeline_start_ms)`, `F1 = frameAt(timeline_end_ms)` → `{kind: "video", clipId, assetId, sourceFrame, rect}`;
- overlay track → each item with `frameAt(start) ≤ n < frameAt(start + duration)`, in list order (items are sorted by start, then id; they may overlap) → `{kind: "text", itemId, text, style}`;
- audio track → nothing.

**Source frame (segment-relative, matches the FFmpeg compiler; DECISIONS 018).** For a video layer, the clip's first output frame `F0` shows exactly `source_in_ms`; frame `n` shows source time `source_in_ms + (n − F0)·1000/fps`. The intermediate frame index is

`sourceFrame = clamp(roundHalfUp((source_in_ms·fps + (n − F0)·1000)·rate_num, 1000·fps·rate_den), 0, frame_count − 1)`

(all integers; values stay below 2^53 for any project within limits).

**Fit (`containRect(w, h, W, H)`).** `w, h` = intermediate size, `W, H` = project size. If `w·H > W·h` (source wider than the canvas) → `dw = W`, `dh = roundHalfUp(h·W, w)`; else `dh = H`, `dw = roundHalfUp(w·H, h)`. `x = floor((W − dw)/2)`, `y = floor((H − dh)/2)`. Integer pixels. The canvas is cleared to black; the bars of an **upper** track's layer are transparent (DECISIONS 015).

**Text (matches the export; DECISIONS 019).** Pure `textLayout(lines: LineMetrics[], style, W, H) -> TextBox`, where `LineMetrics = {width, ascent, descent}` are measured by the caller (`ctx.measureText`: `width`, `actualBoundingBoxAscent`, `actualBoundingBoxDescent`) and `lineAdvance = fontBoundingBoxAscent + fontBoundingBoxDescent` of the font at that size:
- `text.split("\n")`; the block width is the widest line; the block is centred horizontally; **lines are left-aligned inside the block** (as `drawtext`).
- Block height = `ascent(first line) + (lines − 1)·lineAdvance + descent(last line)`.
- `top` → block top at `roundHalfUp(8·H, 100)`; `center` → block top at `floor((H − blockHeight)/2)`; `bottom` → block bottom at `roundHalfUp(92·H, 100)`.
- `background` → `rgba(0, 0, 0, 0.5)` rectangle = the block's box grown by 12 px on every side.
- Font: `font_size` px DejaVu Sans, fill `color`. Text wider than the frame is not wrapped; the canvas clips it.

**`draw(layers, frames, ctx)`** (async): clear to black; for each layer in order: video → `ctx.drawImage(await frames.frame(layer), rect)`; text → background box then lines.

**`FrameSource.frame(layer: VideoLayer) -> Promise<CanvasImageSource>`**: implementations keep **one decoder per `clipId`** (never per asset: two clips of one asset out of order, or on two tracks at once, would need backward seeks; see `render/AGENTS.md`'s per-segment rule).

**`audioPlan(doc, facts) -> {entries, totalSamples}`** at 48 kHz: one entry per clip that sounds: clips on video tracks whose asset `has_audio`, and every clip on an audio track. With `F0, F1` as above:
- `startSample = roundHalfUp(F0·48000, fps)`, `lengthSamples = roundHalfUp(F1·48000, fps) − startSample`;
- `sourceStartSample = source_in_ms·48` (exact; the WAV's sample 0 is source time 0);
- `gain = 1`;
- `totalSamples = roundHalfUp(durationFrames·48000, fps)`.

**Registry and contract.** `src/registry.ts`: `trackKinds = {video: "layer", audio: "mix", overlay: "items"}`, `overlayItemKinds = {text: drawText}`, `properties = {}`, `effects = {}`, `transitions = {}`. The contract test checks that the key sets equal `capabilities.json`'s lists.

**Case tables** (`compositor/cases/`, read by vitest). One JSON array per file; each row is fully explicit (no notation parser):

```json
// scene_at.json
{"id": "clip starting between frames", "fps": 60,
 "tracks": [{"kind": "video", "clips": [{"id": "c1", "asset_id": "a1", "timeline_start_ms": 9, "source_in_ms": 1000, "source_out_ms": 2000}]}],
 "facts": {"a1": {"rate_num": 30, "rate_den": 1, "frame_count": 90, "width": 1920, "height": 1080, "has_video": true, "has_audio": true}},
 "frames": {"0": [], "1": [{"kind": "video", "clipId": "c1", "sourceFrame": 30}], "2": [{"kind": "video", "clipId": "c1", "sourceFrame": 31}]}}
```

```json
// audio_plan.json
{"id": "two clips, 30 fps", "fps": 30, "tracks": […], "facts": {…},
 "entries": [{"clipId": "c1", "startSample": 0, "sourceStartSample": 48000, "lengthSamples": 48000}], "totalSamples": 96000}
```

Rows (rect omitted from `frames` expectations; `containRect` has its own table): gaps; two clips meeting at a frame boundary at 24, 30, 60 and 120 fps; a clip starting off-grid (above); a source frame clamped at `frame_count − 1`; two video tracks (both layers, bottom first); text on two overlay tracks interleaved with video tracks; overlapping text items; an audio track (no layer, one audio entry); an audio-only asset on an audio track; a video asset without audio (no audio entry).

### 2.5 The renderer service (`renderer/`)

- **Image:** `renderer/Dockerfile`, build context = **repo root** (`build: {context: ., dockerfile: renderer/Dockerfile}`): `FROM mcr.microsoft.com/playwright:v1.65.0-noble`, `apt-get install ffmpeg fonts-dejavu-core`, copy the root `package.json`, `package-lock.json` and every workspace's `package.json`, `npm ci -w @editor/renderer -w @editor/compositor` (dev dependencies included: `tsx` and `esbuild` run in the image), copy `compositor/` and `renderer/`, `npm run build:page -w @editor/renderer`. A root `.dockerignore` excludes `data/`, `**/node_modules`, `backend/`, `frontend/`, `.git/`, `spikes/`.
- **Compose:** service `renderer` (internal port 8300, not published), `init: true`, `shm_size: 1gb`, environment `RENDER_MIN_FREE_BYTES`, `RENDER_MAX_DURATION_MS`; `depends_on: backend`. Playwright is pinned **exactly** `1.65.0` in `renderer/` and `frontend/` (`@playwright/test`), so one version and its bundled browsers exist.
- **HTTP API (JSON):**
  - `POST /renders` body `{document, assets: {<id>: AssetFacts & {video_url?: string, audio_url?: string}}, output: {upload_url}}` → `202 {render_id}`. One render at a time: busy → `409 {error: {code: "busy"}}`. Validation (hand-written `validateRequest`, unit-tested) → `400 {error: {code: "invalid_request", message}}`: every clip's asset present; assets used by video clips have `video_url`, `rate_num > 0`, `rate_den > 0`, `frame_count > 0`, `width > 0`, `height > 0`; assets used by audio-track clips have `audio_url`; `durationFrames > 0`; duration ≤ `RENDER_MAX_DURATION_MS` (default 600 000 = 10 min; DECISIONS 020) else code `too_long`.
  - `GET /renders/{id}` → `{status: "running" | "succeeded" | "failed", progress: 0..1, error?: {code, message}, stats?: {seconds, peak_memory_bytes}}`; unknown id → 404. Kept in memory 1 hour after finishing.
  - `DELETE /renders/{id}` → cancels (kills the browser and FFmpeg, deletes temp files; status `failed`, code `cancelled`); 204; unknown → 404.
  - `GET /health` → `{status: "ok"}`.
- **Media proxy (DECISIONS 017):** `GET /media/{render_id}/{asset_id}/video|audio` streams from the payload's `video_url`/`audio_url` (passing `Range` through). The page fetches only same-origin URLs.
- **Process:**
  1. Free space in the temp dir ≥ `RENDER_MIN_FREE_BYTES` (default 2 GiB), else `no_space`.
  2. Launch Chromium (`chromium.launch()`, Playwright's bundled browser), open the page from the renderer's own server, wait for `window.ready` and `document.fonts.ready` (DejaVu Sans loaded with `FontFace` from `/fonts/DejaVuSans.ttf`, served from `/usr/share/fonts/truetype/dejavu/`).
  3. **Audio:** the page fetches each needed WAV once per asset (`/media/…/audio`), `decodeAudioData`, schedules each `audioPlan` entry on an `OfflineAudioContext(2, totalSamples, 48000)` (`source.start(startSample/48000, sourceStartSample/48000, lengthSamples/48000)`), renders, and POSTs a **32-bit float** stereo WAV (phase 0's format; no clipping of mixes above 0 dBFS before the AAC encoder) to `/upload/{render_id}/audio`; Node writes it to the temp dir.
  4. **FFmpeg** starts, reading video from stdin: `-f h264 -r <fps> -i pipe:0 -i audio.wav -map 0:v -map 1:a -vf scale=in_range=pc:out_range=tv,format=yuv420p -c:v libx264 -crf 18 -profile:v high -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv -c:a aac -b:a 192k -ar 48000 -ac 2 -frames:v <durationFrames> -movflags +faststart out.mp4` (built by pure `muxArgs`).
  5. **Video:** the page fetches each needed intermediate whole (`/media/…/video`; DECISIONS 020), demuxes with mp4box (`import MP4Box from 'mp4box'`, its `DataStream` export; a local `mp4box.d.ts` declares the few members used), and keeps one phase-0-style `Reader` **per clip**. A reader re-seeks (to the last keyframe at or before the target) when the target is behind its buffer or more than one GOP (`rate` frames) ahead; target timestamp `round(sourceFrame·1e6·rate_den/rate_num)` µs, matched within half an **intermediate** frame; the reader owns and closes its `VideoFrame`s. For each output frame: `draw(sceneAt(doc, n, facts))` on an `OffscreenCanvas(W, H)`, `new VideoFrame(canvas, {timestamp: round(n·1e6/fps)})`, encode with WebCodecs H.264 High, 40 Mbps, Annex B, `keyFrame` every `fps` frames; the codec string is the smallest level that fits (`avc1.640028` 4.0, `64002A` 4.2, `640033` 5.1, `640034` 5.2 by macroblocks/s and frame size; `isConfigSupported` false → `encode_failed`). Chunks are POSTed in batches of 30 to `/upload/{render_id}/video`; Node writes them to FFmpeg's stdin (backpressure: the POST resolves when written).
  6. Close stdin, wait for FFmpeg, then `PUT output.upload_url` with the file as a streamed body (`content-type: video/mp4`). Delete temp files; `succeeded`, with `stats.peak_memory_bytes` from cgroup v2 `/sys/fs/cgroup/memory.peak` (null if absent). *(2026-12-04: `memory.peak` covers the container's whole life and can't be reset on Docker Desktop's 6.10 kernel, so the render samples `/sys/fs/cgroup/memory.current` every 250 ms and reports the highest value (`renderer/src/memory.ts`); it includes page cache and `/dev/shm`.)*
  - `progress = 0.05·(audio done ? 1 : 0) + 0.90·framesEncoded/durationFrames + 0.05·(uploaded ? 1 : 0)`.
  - *(2026-12-04)* If FFmpeg exits early (e.g. killed for memory), writing to its stdin raises `EPIPE`; the child's stdin and the child itself get error listeners (`renderer/src/pipe.ts` `guardStream`/`writeChunk`) so the render fails with `ffmpeg_failed` instead of an unhandled `'error'` event taking down the whole service.
  - Failures → `failed` with `media_unavailable` (a media fetch ≠ 2xx), `decode_failed`, `encode_failed`, `ffmpeg_failed`, `upload_failed`, `no_space`, `page_error`, `cancelled`; a short message; temp files deleted, browser closed.
- **Storage rule (root rule 5) holds:** the renderer reads media only through backend HTTP endpoints and writes the output only through the upload endpoint.

### 2.6 Backend: the export job behind a setting

- Settings (`config.py`, `.env.example`, compose): `export_renderer: Literal["ffmpeg", "compositor"] = "ffmpeg"`, `renderer_url = "http://renderer:8300"`, `backend_internal_url = "http://backend:8000"`, `render_poll_interval_s = 1.0`, `render_busy_wait_s = 60`, `render_max_duration_ms = 600_000`.
- With `compositor`, `run_export_job`:
  1. `endMs > render_max_duration_ms` → `JobFailed("too_long_for_compositor")`.
  2. Collects every asset used by a clip on any video or audio track (an asset used only on an audio track still needs its intermediate). Not `ready` → `JobFailed("media_not_ready", "N files are still being prepared for export; try again in a moment")`; `failed` → `media_failed` (DECISIONS 016).
  3. Builds the payload with pure `render/payload.py:render_payload(doc, intermediates, assets, backend_url, job_id)`: facts from `IntermediateData` + `AssetInfo.has_video/has_audio`, URLs `{backend_internal_url}/assets/{id}/intermediate/video|audio` (video URL only when `video_key`, audio only when `audio_key`), `upload_url = {backend_internal_url}/internal/exports/{job_id}/output`.
  4. `POST /renders` through `RendererClient`; on 409 `busy` retry every 2 s up to `render_busy_wait_s`, then `renderer_busy`; connection errors → `renderer_unavailable`.
  5. Polls `GET /renders/{id}` every `render_poll_interval_s`, forwarding `progress`. Status `failed` → `JobFailed("render_failed", message, {"code": …})`; 404 → `render_lost`; 5 consecutive connection errors → `renderer_unavailable`; no final status after `300 + 4·duration_s` seconds → `DELETE` then `render_timeout`. If the job itself is cancelled or crashes, it sends `DELETE` (best effort).
  6. Probes `exports/{job_id}.mp4` (missing → `render_failed`) and returns the same result shape as today.
- **`PUT /internal/exports/{job_id}/output`** (`include_in_schema=False`): unknown job → 404 `job_not_found`; not an export → 409 `not_export`; not `running` → 409 `not_running`; streams into `storage.write_stream("exports/{job_id}.mp4", …, max_bytes = 20 GiB)` (over → 413 `file_too_large`, nothing left); a retry overwrites; 204. Unauthenticated like the rest of the POC API (open decision B1); reachable from the host and via the Vite proxy — accepted for the POC.

### 2.7 `/capabilities` and the contract test

- `GET /capabilities` → `CapabilitiesOut {track_kinds: ["video", "audio", "overlay"], overlay_item_kinds: ["text"], properties: [], effects: [], transitions: []}`. `track_kinds` comes from the `Track` union members' `kind` literals; `overlay_item_kinds` from `TextItem.kind`'s literal.
- `compositor/scripts/gen-capabilities.mjs` (`npm run gen:capabilities -w @editor/compositor`) writes `compositor/src/capabilities.json` (sorted keys, 2-space indent, trailing newline) from `${API_URL:-http://localhost:8000}/capabilities`.
- Python `tests/unit/test_capabilities.py`: the committed JSON equals the endpoint's payload. Path: `CAPABILITIES_JSON` env var, default `../compositor/src/capabilities.json` relative to `backend/`; the compose `backend` service mounts `./compositor/src:/compositor-src:ro` and sets `CAPABILITIES_JSON=/compositor-src/capabilities.json`; CI runs from the checkout (default path). If the file is absent the test **fails** with a message naming the mount (it must never silently pass).
- TypeScript `compositor/test/contract.test.ts`: `registry.ts` keys == `capabilities.json` lists, both directions.

### 2.8 npm workspaces

- Root `package.json`: `"workspaces": ["compositor", "frontend", "renderer"]`; one root `package-lock.json` (moved from `frontend/`).
- `frontend` compose service: mounts the repo root at `/app`, `working_dir: /app/frontend`, command `sh -c "cd /app && npm ci && cd frontend && npm run dev -- --host 0.0.0.0"`, named volumes for `/app/node_modules`, `/app/frontend/node_modules`, `/app/compositor/node_modules`, `/app/renderer/node_modules` (so host folders never shadow the container's Linux binaries).
- `.gitlab-ci.yml` frontend job: `npm ci` at the root, then `npm run check -w frontend`, `npm run build -w frontend`, `npm run check -w @editor/compositor`, `npm run check -w @editor/renderer`.
- The frontend does not import `compositor` yet (A4 does).

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Extend the FFmpeg filter graph for multi-track | Two implementations (preview, export) forever; G7. |
| Chromium inside the backend container | A 1 GB image and a browser in the API process; G9. |
| Shared Docker volume for media/output | Breaks the storage interface (root rule 5) and S3 later. |
| CORS on the backend, or Chromium without web security | Opens the API / bad practice; the renderer proxy costs one hop (DECISIONS 017). |
| Exact-clock source frames | Differs from existing exports by up to half a frame (DECISIONS 018). |
| Match the preview's text box | Changes how shipped exports look (DECISIONS 019). |
| Stream media by range requests now | More work for A2's thin slice; added before A5 (DECISIONS 020). |
| 16-bit mix WAV | Clips mixes above 0 dBFS; phase 0 used float. |
| Audio as a property of video clips only | No place for music or voice-over. |
| Wait for intermediates in the export job | A silent multi-minute wait (DECISIONS 016). |
| Hand-written TS document types | Drift from Python (G10). |

## 4. Detailed implementation

### 4.1 Backend

| File | Change |
|---|---|
| `app/domain/document.py`, `invariants.py`, `notation.py` | §2.1 (types, accessors, `kind` switches, audio invariants, notation prints audio tracks like video tracks). |
| `app/operations/common.py`, `placement.py`, `add_clip.py`, `move_clip.py`, `split_clip.py`, `remove_ranges.py`, `tracks.py` | §2.1 rules and `kind` switches; `find_clip` over clip tracks; `clip_track_for(doc, track_id, kind)` resolves an optional track id to a clip track of the given kind (`track_not_found`, `track_kind_mismatch`); `AddTrackParams.kind` gains `"audio"`. |
| `app/operations/read_tools.py` | `asset_view` gains `has_video`. |
| `app/media/probe.py`, `app/db/models.py`, `alembic/versions/0005_asset_has_video.py`, `services/assets.py`, `services/projects.py` (`asset_info`), `api/schemas.py` (`AssetOut.has_video`) | §2.2. |
| `app/media/transcode.py`, `app/domain/media.py` (`IntermediateData.video_key: str \| None`), `app/api/projects.py` (`no_video`, proxy content type by key suffix) | §2.2 media layers. |
| `app/jobs/handlers.py` | Analyze: `shots`/`captions` skipped without video. Export: §2.6. |
| `app/render/compiler.py` | §2.3 rejection. |
| `app/render/client.py` (new) | `RendererClient` protocol (`start`, `status`, `cancel`), `HttpRendererClient` (httpx, timeouts 10 s), `RenderStatus`, `RendererBusy`, `RendererUnavailable`, `RenderNotFound`. |
| `app/render/payload.py` (new, pure) | `assets_for_export(doc)`, `render_payload(...)`. |
| `app/api/internal.py`, `app/api/capabilities.py` (new), `main.py` | Routes §2.6, §2.7. |
| `app/deps.py`, `main.py` | `AppDeps.renderer` (`create_app(renderer=...)` for tests). |
| `tests/support/dsl.py`, `assertions.py` | `.audio_track(id, …)`; `assert_no_overlaps` covers audio tracks; notation. |

### 4.2 `compositor/`

```
compositor/
  package.json            # @editor/compositor; scripts typecheck, test, check, gen:types, gen:capabilities
  tsconfig.json, vitest.config.ts
  scripts/gen-capabilities.mjs
  src/schema.d.ts (generated), src/types.ts, src/capabilities.json (generated)
  src/round.ts            # roundHalfUp, frameAt, endMs, durationFrames
  src/scene.ts            # sceneAt, Layer types, sourceFrame
  src/fit.ts              # containRect
  src/text.ts             # textLayout (pure), drawText
  src/draw.ts             # draw, FrameSource type
  src/audio.ts            # audioPlan
  src/registry.ts, src/index.ts
  cases/scene_at.json, cases/audio_plan.json
  test/cases.test.ts, test/fit_text.test.ts (containRect + textLayout tables), test/contract.test.ts
  AGENTS.md, CLAUDE.md
```

### 4.3 `renderer/`

```
renderer/
  package.json            # @editor/renderer; deps playwright 1.65.0 (exact), mp4box 0.5.3, @editor/compositor; dev tsx, esbuild, vitest, typescript
  Dockerfile, tsconfig.json, vitest.config.ts
  src/server.ts           # HTTP API, media proxy, page + font static, page upload endpoints
  src/render.ts           # one render: checks, Chromium, FFmpeg child process, upload, stats, cancel
  src/validate.ts         # validateRequest (pure)
  src/ffmpeg.ts           # muxArgs, codecFor (pure)
  page/index.html, page/main.ts, page/reader.ts, page/mp4box.d.ts   # bundled by esbuild into dist/page.js
  src/memory.ts           # PeakSampler (2026-12-04)
  src/pipe.ts             # guardStream, writeChunk (2026-12-04)
  test/validate.test.ts, test/ffmpeg.test.ts, test/memory.test.ts, test/pipe.test.ts
  AGENTS.md, CLAUDE.md
```

### 4.4 Tests

| Where | Test |
|---|---|
| `compositor/test/` | The two case tables (§2.4 rows); `containRect` table (1920×1080 into 1920×1080, 720×1280 into 1920×1080 → 608×1080 at x=656, 640×360 into 1280×720, 1080×1080 into 1920×1080, odd sizes); `textLayout` table (top/center/bottom, one and two lines, background box, wide text); contract. |
| `renderer/test/` | `validateRequest` table (each rule above, valid request passes); `muxArgs`; `codecFor` (1920×1080@30 → `avc1.640028`, @60 → `64002A`, 3840×2160@30 → `640033`, @60 → `640034`). |
| `backend/tests/unit/` | Rows added to `test_operations.py` (audio `add_clip`/`move_clip` rules, split/trim/delete of an audio clip), sync-lock rows **S17** ripple delete on main moves a sync-locked audio track, **S18** an audio track with sync-lock off stays, **S19** negative ripple blocked by an audio clip → `ripple_blocked`, **S20** a locked audio track never moves, **S21** `remove_ranges` without `track_id` cuts the audio track, **S22** `remove_ranges(track_id=main)` blocked by an audio clip → `ripple_blocked`; invariants for audio tracks; `parse_probe` audio-only and no-stream; `render_payload` table; compiler rejects audio-track clips; capabilities JSON. |
| `backend/tests/integration/` | Export with `export_renderer="compositor"` and a **fake `RendererClient`**: `too_long_for_compositor`, `media_not_ready`, `media_failed`, busy-then-free, `renderer_busy` after the wait (wait pinned to 0.1 s), `render_failed`, `render_lost`, success (the fake PUTs bytes through the internal route, then the job probes them — a real tiny MP4 made with FFmpeg); internal route 404/409/204; `/capabilities`; audio-only asset: `/intermediate/video` → `no_video`, proxy `audio/mp4`. The harness pins `export_renderer="ffmpeg"` and `render_poll_interval_s=0.01` unless a test overrides. |
| `backend/tests/media/` | Replaced upload tests (§2.2); an audio-only upload builds an `.m4a` proxy and a WAV intermediate; analysis skips shots/captions. |
| **Parity** `backend/tests/render_service/test_parity.py` (marker `renderer` in `pyproject.toml`; skipped unless `RENDERER_URL`'s `/health` answers; run with `docker compose up -d renderer && docker compose run --rm backend pytest -m renderer`) | The harness app is served by a **real uvicorn server** on port 0 in the test loop; `backend_internal_url = http://<this container's IP>:<port>` (`socket.gethostbyname(socket.gethostname())`), `export_renderer="compositor"`. Each case uploads generated clips, `wait_for_job`s their media jobs, edits, exports, `wait_for_job`s the export. Cases: (1) the edit sequence of `test_edit_and_export_end_to_end` (same asserts: 6000 ms, 1920×1080, 60 fps; green at 2000 ms; red at 3500 ms; blue centre and black pillarbox at 5000 ms); (2) text past the end at 120 fps (same asserts); (3) **two video tracks**: blue 1920×1080 3 s on main, green 720×1280 on an upper track at 1000-3000 ms → at 2000 ms green in `crop=200:200:860:440`, blue in `crop=100:100:100:490` (pillarbox shows the track below), at 500 ms blue centre; (4) **audio track**: a silent red 3 s clip on main, and an audio-only asset (`sine=frequency=1000`, amplitude 0.25 ≈ −12 dBFS peak, 3 s, **stereo**: a mono source is upmixed at −3 dB per channel by both exporters, *2026-12-04*) on an audio track at 1000-3000 ms → `mean_volume` of 0-900 ms < −60 dB, of 1100-2900 ms between −18 and −13 dB (a −12 dBFS-peak sine reads ≈ −15 dB mean); (5) **text**: white "Hello" (font 120) bottom with background over a black clip → mean of `crop=W/3:150:W/3:H·0.92-150` brighter than (16,16,16) and the corner `crop=100:100:0:0` black. For cases 1, 2 and 5, the same document is also exported with `export_renderer="ffmpeg"` and compared: equal frame count, and mean colour within ~~12~~ **16** per channel (DECISIONS 022, *2026-12-04*: Chromium's BT.709 conversion darkens saturated blue by up to 12.5 levels) at the sampled crops at 500, 2000, 3500, 5000 ms (where inside the duration). Test clips are BT.709-tagged (DECISIONS 021). |

### 4.5 Measurements

`scripts/measure_render.py` (backend container, `-v plans`), with the stack and renderer running: for each file given (default: every `/data/media/*/original.*` with a ready intermediate, plus A3's generated 4K60 clip uploaded through the API first; `--no-4k` skips it, *2026-12-04*), builds a one-clip 60 s document and sends it **directly** to the renderer (`POST /renders` with the running backend's intermediate URLs; the output goes to a throwaway `upload_url` served by the script itself on its container IP, so no export job is involved) and records wall time, × real time and `stats.peak_memory_bytes`. Results in `plans/results/07-a2-compositor-renderer-<date>.md` together with the parity results (07 §11 re-measure).

### 4.6 Docs (same change)

- New `compositor/AGENTS.md`, `renderer/AGENTS.md` + `CLAUDE.md` shims.
- Root `AGENTS.md`: stack table gains the renderer service (Node + Playwright + Chromium, G9); repository layout gains `compositor/`, `renderer/`, root `package.json`; rule 4 notes the compositor path behind `EXPORT_RENDERER`.
- `backend/AGENTS.md`: operation catalog (audio tracks, `add_track` audio), rendering section, export settings, audio-only assets, tables (`assets.has_video`), concurrency.
- AGENTS.md of `app/domain`, `operations`, `render`, `jobs`, `api`, `media`, `services`, `db`, `alembic`, `tests`, `tests/support`; `frontend/AGENTS.md` (workspaces, root `npm ci`, CI), `frontend/src/features/library/AGENTS.md`.
- `07-foundations.md` §4/§5: note that this spec supersedes the API sketch and the `gen:api` sentence.
- `plans/07-execution.md` tracker; `DECISIONS.md` for any new decision.

### 4.7 Acceptance criteria

- **R1.** The parity check passes (all five cases).
- **R2.** All existing backend and frontend tests pass (with the two replaced upload tests); agent eval unchanged.
- **R3.** With `EXPORT_RENDERER=compositor`, exporting a real project from the UI works end to end.
- **R4.** Render speed and peak memory recorded.
- **R5.** Contract tests pass both ways.

## 5. Risks and known limits

| Risk | Mitigation |
|---|---|
| Canvas text differs slightly from `drawtext` | Parity compares regions, not pixels; same font file. |
| Whole-file media in the page | 10-minute cap for the compositor path (DECISIONS 020); streaming before A5. |
| 4K exports exceed Chromium memory | Measured (R4); one render at a time; `shm_size`. |
| Workspaces break the frontend dev container | Separate commit; named volumes for every `node_modules`; frontend checks first. |
| linux/amd64 unmeasured (phase 0 lesson 5) | Recorded; the image is multi-arch. |
| Anamorphic (non-square pixel) sources | Not corrected by the intermediate; known gap. |
| The 1 GB renderer image slows `docker compose up --build` | Accepted (G9). |

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| A2-a | Audio tracks in A2 | Yes, HTTP only until A5 | user, 2026-12-01 (DECISIONS 014) |
| A2-b | Audio-only uploads | Accepted by the backend in A2 | user, 2026-12-01 (DECISIONS 014) |
| A2-c | Upper-track letterbox bars | Transparent | user, 2026-12-01 (DECISIONS 015) |
| A2-d | Export when intermediates aren't ready | Fail fast | user, 2026-12-01 (DECISIONS 016) |
| A2-e | How the page gets media | Renderer proxies backend URLs; output via `PUT /internal/exports/{job}/output` | user, 2026-12-01 (DECISIONS 017) |
| A2-f | Switch | `EXPORT_RENDERER=ffmpeg` default; A5 flips it | 07-execution |
| A2-g | Compositor document types | Generated from OpenAPI | *(rec.)* |
| A2-h | npm workspaces now | Yes | 07 §7 |
| A2-i | Source-frame rule | Segment-relative (in point first) | user, 2026-12-01 (DECISIONS 018) |
| A2-j | Text layout | Match the export; multi-line | user, 2026-12-01 (DECISIONS 019) |
| A2-k | Media memory | Whole files, 10-minute cap; streaming before A5 | user, 2026-12-01 (DECISIONS 020) |
| A2-l | Default exporter and audio tracks | FFmpeg compiler rejects audio-track clips | *(rec.)* |
| A2-m | Mix WAV format | 32-bit float (phase 0) | *(rec.)* |
