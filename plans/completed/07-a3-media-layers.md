# 07-a3: Proxy and intermediate media layers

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

Status: **implemented 2026-12-01** ([results](../results/07-a3-media-layers-2026-12-01.md)); goldfish-tested and decisions confirmed by the user the same day. Reasoning: [DECISIONS.md](../../DECISIONS.md) 010-013. Step A3 of [07-execution.md](../07-execution.md), built **before A2** (user, 2026-12-01: the renderer reads intermediates). Architecture: [07-foundations.md](../07-foundations.md) §5 ("Media per asset"), decisions G8, G14.

Read first: root [AGENTS.md](../../AGENTS.md); [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/media/AGENTS.md`, `app/services/AGENTS.md`, `app/jobs/AGENTS.md`, `app/api/AGENTS.md`, `app/db/AGENTS.md`, `app/storage/AGENTS.md`, `backend/alembic/AGENTS.md`, `backend/tests/AGENTS.md`; [frontend/AGENTS.md](../../frontend/AGENTS.md), `frontend/src/features/preview/AGENTS.md`, `frontend/src/shared/AGENTS.md`.

## 1. Problem

Phase A needs two derived copies of every uploaded video:

1. **Intermediate** (for exports, A2). The renderer composites in headless Chromium and decodes with WebCodecs. Originals can be any codec FFmpeg reads (HEVC, ProRes, DNxHD, VFR phone footage); the browser can't decode many of them, or can't seek them frame-exactly. Phase 0 chose a full-quality, browser-decodable intermediate (G8).
2. **Proxy** (for the editor preview). The preview plays originals today (open decision D1): HEVC/ProRes/MKV show "Preview unavailable", and large 4K files stutter. A small H.264 file with frequent keyframes plays and scrubs everywhere (G14).

Neither exists yet, and existing assets need them too.

## 2. Technical plan

**Two media layers per asset, `proxy` and `intermediate`, made by FFmpeg in a new background job kind `media`.**

- On upload, the route queues an `analyze` job (as today) **and** a `media` job for both layers. The media job is started as its own asyncio task (`deps.start_background(...)`), **not** through FastAPI `BackgroundTasks`, because `BackgroundTasks` runs its tasks one after another and the media job would wait for Whisper.
- Each layer has a row in a new table `asset_media`: status (`pending` / `running` / `ready` / `failed`; no `skipped`), `version`, `data` (storage keys and facts), `error`. It mirrors `asset_analyses` but is a separate table (§3).
- Files live under the asset's storage prefix: `media/{asset_id}/proxy.mp4`, `media/{asset_id}/intermediate.mp4`, `media/{asset_id}/intermediate.wav` (only if the asset has audio). Deleting an asset or project already deletes the whole prefix; the rows cascade.
- **Startup backfill:** when the app starts, every asset with a layer that has no row or is `pending`/`running` (left by a restart) gets one new `media` job for those layers. Layers that are `ready` or `failed` are left alone. **Version bumps do not rebuild existing layers** (as for the index, open decision B7); use `POST /assets/{id}/media`.
- **Serving:** `GET /assets/{id}/proxy` (range requests, for the preview) and `GET /assets/{id}/intermediate/video`, `GET /assets/{id}/intermediate/audio` (for the renderer in A2). `AssetOut` gains `media: {proxy, intermediate}` statuses.
- **Rebuild:** `POST /assets/{id}/media` re-runs both layers (or the ones named).
- **The preview uses the proxy** (user, 2026-12-01): the existing player loads `/assets/{id}/proxy` for a clip whose asset's proxy is `ready`, and the original otherwise. This closes open decision D1; A4 later replaces the preview engine but keeps the proxy.

### 2.1 Encoding

| Layer | Video | Audio | Container |
|---|---|---|---|
| `intermediate` | Source resolution (display orientation: FFmpeg auto-rotates), even dimensions; **constant frame rate** at the intermediate rate (below), starting at source time 0; `libx264 -preset medium -crf 12 -profile:v high -pix_fmt yuv420p -g <round(rate·1 s)> -keyint_min <same> -sc_threshold 0 -bf 0` | none in the MP4 | MP4, `+faststart` |
| `intermediate` audio sidecar | | Only if `has_audio`: first audio stream, starting at source time 0, `-ac 2 -ar 48000 -c:a pcm_s16le` | WAV |
| `proxy` | Size from `proxy_size()` (shorter side `min(540, source shorter side)` rounded down to even, longer side scaled to match and even; computed in Python, so the filter is a plain `scale=W:H`); the source's own frames (no frame-rate conversion); `libx264 -preset veryfast -crf 23 -profile:v main -pix_fmt yuv420p -g <round(rate·0.5 s)> -keyint_min <same> -sc_threshold 0` | If `has_audio`: AAC 128 kbps stereo 48 kHz | MP4, `+faststart` |

**Intermediate rate:** the asset's probed `fps_num/fps_den`, except that a rate **above 120 fps becomes 60/1** (user, 2026-12-01: some files report 90000 fps; real slow-motion above 120 fps loses frames, a known gap). The proxy's GOP uses the same capped rate.

**Alignment contract (A2 relies on it):** source time 0 is the original's container start, the same origin the existing export uses for `source_in_ms` (FFmpeg shifts every stream by the container start time). Intermediate frame `i` shows source time `i · fps_den / fps_num` seconds: the `fps` filter runs with `start_time=0`, so if the video stream starts after 0 its first frame is repeated back to 0. WAV sample 0 is source time 0: `-af aresample=async=1:first_pts=0` pads leading silence when the audio starts after 0.

Why: CFR intermediates make "the frame at source time t" a simple index, which the renderer's frame-exact reader needs (VFR phone footage otherwise has no frame within half a frame of some times). No B-frames and a 1 s GOP keep the decode-forward distance short. Phase 0 used a 30-frame GOP at 30 fps; A3 states it in seconds, so at 60 fps it is 60 frames (a deliberate change; A2 measures render speed). The proxy's 0.5 s GOP makes `<video>` seeks fast; 540p is enough for an editor stage.

**Keying:** layers are keyed by (asset, layer). G21's general "derived media keyed by asset + recipe + params" (pitch-corrected audio, stabilization, ...) is for phase B; proxy and intermediate are fixed recipes with a version number.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Store the layers as rows in `asset_analyses` (new enum values) | Every index reader (`load_indexes`, `analysis_statuses`, `map_to_timeline`, the agent) would have to filter them out; the footage index and derived media have different consumers. A twin table costs one migration and one small service. |
| Run the transcodes inside the `analyze` job | The index would wait behind two transcodes (minutes for long 4K files), and Whisper would wait behind FFmpeg. |
| Make intermediates lazily, at the first export | The first export would take a transcode longer, and A2's renderer would need a "not ready yet" path mid-render. On upload matches G8. |
| VP9 or AV1 intermediates | Phase 0: same correctness, 4× (VP9) and 20× (AV1) slower to encode. |
| Float WAV sidecar (as in phase 0) | Twice the size for no audible gain from 16-bit sources; `decodeAudioData` reads both. |
| A backfill script instead of startup backfill | Someone has to remember to run it; startup backfill is idempotent and cheap to check. |
| Keep the preview on originals until A4 | Users keep seeing "Preview unavailable" for common camera formats until then; the simple switch is small. |
| Fail or keep absurd frame rates | Failing blocks exports of odd files; keeping makes enormous intermediates. |

## 4. Detailed implementation

All backend paths are under `backend/`.

### 4.1 Domain and DB

| File | Change |
|---|---|
| `app/domain/media.py` (new) | `MediaLayerName = Literal["proxy", "intermediate"]`; `MEDIA_LAYERS = ("proxy", "intermediate")` (run order: proxy first, so the preview improves sooner); `MediaStatus = Literal["pending", "running", "ready", "failed"]`; `ProxyData`: `key`, `width`, `height`, `size_bytes`; `IntermediateData`: `video_key`, `audio_key: str \| None`, `width`, `height`, `fps_num`, `fps_den` (the **intermediate's** rate, after the cap), `frame_count`, `size_bytes` (MP4 + WAV). |
| `app/db/models.py` | `MediaRow` (`asset_media`): `asset_id` (FK `assets.id` `ON DELETE CASCADE`, PK), `layer` (Enum `proxy`, `intermediate`, name `media_layer`, PK), `status` (Enum `pending`, `running`, `ready`, `failed`, name `media_status`), `version` (int), `data` (JSON, null unless ready), `error` (String(1000), null), `updated_at`. **`JobRow.kind` gains `media`.** |
| `alembic/versions/0004_asset_media.py` | Creates `asset_media`; alters `jobs.kind` to add `media` (as 0002 did for `analyze`). Downgrade: `DELETE FROM jobs WHERE kind = 'media'`, narrow the enum, drop the table. No data migration (startup backfill fills it). |

### 4.2 Transcoding (`app/media/transcode.py`, new)

- `PROXY_VERSION = 1`, `INTERMEDIATE_VERSION = 1`, `VERSIONS` by layer.
- `MediaAsset` (frozen dataclass): `asset_id`, `path` (local path of the original), `width`, `height`, `fps_num`, `fps_den`, `has_audio`, all from the `assets` row. **The original is not re-probed.**
- Pure: `proxy_size(width, height)`; `gop(fps_num, fps_den, seconds) = max(1, round(fps_num · seconds / fps_den))`; `intermediate_rate(fps_num, fps_den)` (> 120 fps → (60, 1)); `proxy_args(src, dst, asset)`; `intermediate_video_args(src, dst, asset)` (`-vf fps=<rate>:start_time=0,scale=trunc(iw/2)*2:trunc(ih/2)*2,format=yuv420p -fps_mode cfr ...`); `intermediate_audio_args(src, dst)` (`-af aresample=async=1:first_pts=0 -ac 2 -ar 48000 -c:a pcm_s16le`); key helpers `proxy_key`, `intermediate_video_key`, `intermediate_audio_key`.
- `async build_layer(layer, asset, storage, *, ffmpeg_bin, ffprobe_bin, min_free_bytes)`:
  - First checks `storage.free_bytes() < min_free_bytes` → raises `NotEnoughSpace("not enough free disk space")`.
  - Writes through `storage.new_local_file(key)`, runs FFmpeg with `run_capture`, `probe()`s the video output for `width`/`height`; the intermediate counts frames with `ffprobe -count_packets`.
  - The intermediate writes the MP4, then the WAV; if the WAV fails, the MP4 is deleted. Nothing is stored on failure.
- `Storage.free_bytes() -> int` (sync) is a new protocol method; `LocalStorage` returns `shutil.disk_usage(root).free`.
- `media/ffmpeg.run_capture` kills its FFmpeg process when the awaiting task is cancelled (shutdown cancels background jobs).

### 4.3 Service, job, startup

| File | Change |
|---|---|
| `app/services/media.py` (new) | `ordered(layers)`; `start_media(session, asset, layers)` (replace the rows with `pending`, create a `media` job with input `{asset_id, layers}`); `active_media_job`; `request_media(session, asset_id, layers)` (empty or missing `layers` = both; a queued/running media job for the asset → 409 `media_busy`); `media_statuses(session, asset_ids)` (a missing row reads as `pending`); `load_media(session, asset_id, layer)` → data model or `None` unless `ready`; `ready_media_or_404` (unknown asset → 404 `asset_not_found`; not ready → 404 `media_not_ready`); `set_media(session_factory, asset_id, layer, status, data=, error=, version=)` — an **upsert** (`INSERT … ON DUPLICATE KEY UPDATE`); if the asset was deleted meanwhile (FK error) it does nothing; `error` truncated to 1000 chars; `assets_needing_media(session)`; `queue_missing_media(session_factory) -> list[job_id]`. |
| `app/jobs/handlers.py` | `run_media_job(deps, ctx)`, mirroring `run_analyze_job`: missing asset row → `JobFailed("asset_missing")`; opens the original with `storage.local_path` (file missing → every requested layer not yet done is `failed` with "the file is missing", `JobFailed("asset_missing")`); runs the requested layers in `MEDIA_LAYERS` order: `running` → `build_layer` → `ready` with data and version, or `failed` with the public error; one failing layer does not stop the other; progress = layers done / layers; any failure → `JobFailed("media_failed", …, {"layers": results})`. The public error is `_public_error` (no type prefix for `FfmpegError` / `NotEnoughSpace`) with the original's path and the data directory replaced. A crash outside a layer leaves rows `pending`/`running`; the next startup backfill re-queues them. Registered as job kind `media`. |
| `app/config.py`, `.env.example` | `media_concurrency: int = 1`, `media_min_free_bytes: int = 5 GiB` (`MEDIA_CONCURRENCY`, `MEDIA_MIN_FREE_BYTES`). |
| `app/deps.py` | `AppDeps.background: set[Task]`, `start_background(coroutine)` (keeps a reference until done), `cancel_background()`. |
| `app/main.py` (lifespan) | The runner gets `"media": settings.media_concurrency`. After the existing job/analysis recovery: `queue_missing_media` and `start_background(runner.run(job_id))` for each; logs "queued derived media for N asset(s)". On shutdown, `cancel_background()` before `engine.dispose()`. |

### 4.4 API

| Route | Behaviour |
|---|---|
| `POST /projects/{id}/assets` | Also `start_media(..., MEDIA_LAYERS)` and `deps.start_background(deps.runner.run(job.id))`. Response `media` = both `pending`. |
| `GET /assets/{id}`, `GET /projects/{id}/assets` | `AssetOut.media: dict[MediaLayerName, MediaStatus]` ("Derived media status: proxy for the preview, intermediate for exports."). |
| `GET /assets/{id}/proxy` | `FileResponse` (range requests) of the key from `load_media`, via `storage.response_path(key)`, `media_type="video/mp4"`. Not ready, or ready but the file is gone → 404 `media_not_ready`. Unknown asset → 404 `asset_not_found`. |
| `GET /assets/{id}/intermediate/video` | Same for the intermediate MP4. |
| `GET /assets/{id}/intermediate/audio` | The WAV (`audio/wav`); not ready → 404 `media_not_ready`; asset without audio → 404 `no_audio`. |
| `POST /assets/{id}/media` | Body `MediaRequest {layers?: MediaLayerName[]}` (missing or empty = both). 202 `{job_id}`, started with `start_background`. While a `media` job for the asset is queued/running → 409 `media_busy`. Unknown layer name → 422. While a layer rebuilds it reads `pending`, so the preview falls back to the original until it is ready again. |

### 4.5 Frontend (preview uses the proxy)

| File | Change |
|---|---|
| `src/shared/api/schema.d.ts`, `types.ts` | Regenerated (`npm run gen:api`): `Asset.media`. |
| `src/shared/api/client.ts` | `assetProxyUrl(assetId)`. |
| `src/features/preview/source.ts` (new, pure) | `previewSrc(asset: Asset \| undefined, assetId) -> string`: the proxy URL if `asset?.media.proxy === 'ready'`, else `assetFileUrl(assetId)`. Table-tested in `source.test.ts`. |
| `src/features/preview/usePlaybackEngine.ts` | Takes `srcFor: (assetId) => string` (built by `Preview` from `useAssets(projectId).data` and `previewSrc`). An element caches by **URL** (`dataset.src`): when it loads a clip, it sets `src` only if `srcFor(asset)` differs from what it holds. There is **no reload mid-clip**: a proxy that becomes ready is picked up the next time a clip of that asset is loaded (seek into it, the next boundary, or pause/play). Decode errors are recorded per **URL** (`unplayable: Set<url>`), so a newly ready proxy gets a fresh try. |
| `src/features/preview/Preview.tsx` | Shows "Preview unavailable…" when `unplayable.has(srcFor(showingAsset))`. |
| `src/features/editor/model/assets.ts` | Keeps polling every 2 s while any asset has a media layer `pending`/`running` (as for the index). |
| `src/test/` | The asset builder and fake backend include `media` (default both `ready`); the fake backend serves `/assets/:id/proxy`. |

No new UI elements. (Media status in the library is out of scope; plan 08 covers upload messaging.)

### 4.6 Measurements

`scripts/measure_media.py` runs in the backend container:

```
docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend python -m scripts.measure_media
```

With no arguments it measures every `/data/media/*/original.*` (the real uploads) plus a generated clip: 60 s 3840×2160 at 60 fps from `testsrc2=s=3840x2160:r=60:d=60` with `noise=alls=20:allf=t+u` (so it doesn't compress trivially), encoded `libx264 -crf 18`. For each file and layer it records: source codec/resolution/fps/duration/size, encode wall time, output size, × real time, and peak memory of FFmpeg (`-benchmark` `maxrss`). It writes `plans/results/07-a3-media-layers-<date>.md`. The render-speed re-measure from 07 §11 moves to A2 (it needs the renderer).

### 4.7 Tests

| Where | Test |
|---|---|
| `tests/unit/test_transcode.py` | `proxy_size`: 1920×1080 → 960×540, 1080×1920 → 540×960, 3840×2160 → 960×540, 640×360 → 640×360 (no upscale), 1280×537 → 1278×536, 1080×1080 → 540×540. `gop` (fps, 0.5 s, 1.0 s): 30/1 → 15, 30; 30000/1001 → 15, 30; 60/1 → 30, 60; 24/1 → 12, 24; 1/1 at 0.5 s → 1. `intermediate_rate`: 30/1, 120/1 unchanged; 90000/1 and 240/1 → 60/1. Builders: proxy with/without audio (`-map 0:a:0` + AAC vs `-an`), intermediate video (`fps=30000/1001:start_time=0`, `-fps_mode cfr`, `-bf 0`, `-g 30`, `-crf 12`, High), audio (`pcm_s16le`, 48000, 2 channels, `aresample=async=1:first_pts=0`). |
| `tests/media/test_media_layers.py` (real FFmpeg) | `make_clip` 1280×720 30 fps 3 s with audio → proxy: H.264 960×540, AAC 48 kHz, first three keyframe times 0, 0.5, 1.0 s (± 0.02); intermediate: H.264 High yuv420p 1280×720, `has_b_frames == 0`, `r_frame_rate == "30/1"`, `frame_count == 90`, WAV `pcm_s16le` 48 kHz 2 ch. A clip without audio → proxy has only a video stream, `audio_key is None`. A clip with `rotate=90` → asset 720×1280, proxy 540×960, intermediate 720×1280. A VFR source (made inline: `testsrc2` 2 s with `setpts='if(lt(N,30),N/30,1+(N-30)/15)/TB'`, `-fps_mode passthrough`; the test asserts the source really is variable) → intermediate `r_frame_rate == avg_frame_rate ==` the asset rate and `frame_count` within 2 of duration × rate. **Audio offset:** a clip whose audio starts 200 ms after the video (`-itsoffset 0.2` on the audio input) → the WAV's first 150 ms are silent and the tone is present at 300 ms. Free-space guard: `min_free_bytes` above free space → `NotEnoughSpace`, nothing written. **Upload:** `test_an_upload_gets_both_layers_and_the_api_serves_them` uploads a generated clip, polls `GET /jobs/{id}` of the asset's `media` job until final (helper `wait_for_job`), then both statuses are `ready`, `/proxy` with `Range: bytes=0-9` → 206 with 10 bytes and `video/mp4`, `/intermediate/video` and `/intermediate/audio` → 200 (`audio/wav`). |
| `tests/integration/test_api_media.py` | Asset row (via `insert_asset`, no file) without media rows → `GET /assets/{id}` shows both `pending`; `set_media(... ready, data=ProxyData(...))` on a missing row inserts it and a file written to storage is served (206 for a range); ready but file deleted → 404 `media_not_ready`; not ready → 404 `media_not_ready`; unknown asset → 404 `asset_not_found`; intermediate ready with `audio_key=None` → audio 404 `no_audio`. Rebuild: `POST /assets/{id}/media` → 202 and a `media` job row with `input.layers == ["proxy", "intermediate"]`; `{"layers": []}` → both; `{"layers": ["proxy"]}` → only proxy; a `queued` `media` job row inserted directly → 409 `media_busy`; `{"layers": ["thumbs"]}` → 422. `assets_needing_media` lists an asset with no rows and one with a `running` row, not one with `ready` + `failed`. Deleting the project removes the rows. `set_media` for a deleted asset does nothing. |
| `tests/conftest.py` | `asset_media` added to `TABLES`; the harness pins `media_min_free_bytes=0`. Existing upload tests (export, analysis end to end) now also run media jobs (small clips, well under a second each); they don't wait for them, and shutdown cancels them. |
| Frontend | `features/preview/source.test.ts`: `previewSrc` table (proxy ready → `/assets/a1/proxy`; pending/running/failed/no asset → `/assets/a1/file`). Existing tests keep passing with the new `media` field. |

### 4.8 Docs (same change)

- `backend/app/media/AGENTS.md`: `transcode.py`, the two layers, versions, alignment contract, rate cap; drop "Proxies, thumbnails, and waveforms will also live here" in favour of what exists.
- `backend/app/services/AGENTS.md` (`media.py`), `app/jobs/AGENTS.md` (`media` kind, concurrency setting, startup backfill, scheduling with `start_background`), `app/api/AGENTS.md` (routes), `app/db/AGENTS.md` + `alembic/AGENTS.md` (0004), `app/storage/AGENTS.md` (keys, `free_bytes`), `app/domain/AGENTS.md` (`media.py`), `app/AGENTS.md` (`deps.py` background tasks).
- `backend/AGENTS.md`: Preview section ("On upload … generates a proxy" becomes true; thumbnails/waveform still later); "Exports always render from the original files" → "Exports render from originals with FFmpeg today; from A2, from intermediates (G8)"; MySQL tables list gains `asset_media`; jobs `kind` list gains `media` (drop "later proxy"); `assets` row note "(proxy columns added with proxies)" → "(derived media in `asset_media`)"; concurrency list gains `media` 1.
- `backend/scripts/AGENTS.md`: `measure_media.py`. `backend/tests/AGENTS.md`: `test_media_layers.py`, `test_api_media.py`, `TABLES`.
- `frontend/src/features/preview/AGENTS.md`: proxy when ready, URL cache, `unplayable` per URL. `frontend/src/shared/AGENTS.md`: `assetProxyUrl`.
- `plans/open-decisions.md`: D1 moves to Decided (proxies, A3).
- `plans/07-execution.md` tracker row A3.

### 4.9 Acceptance criteria

- **M1.** Uploading a video produces `ready` proxy and intermediate layers that match §2.1 (media tests).
- **M2.** Existing assets get both layers after a restart with no user action.
- **M3.** The preview plays HEVC (or any FFmpeg-readable) uploads once the proxy is ready: checked by hand with an HEVC file in the running app, and by `source.test.ts`.
- **M4.** Measurements recorded in `plans/results/`.
- **M5.** Backend `make test lint typecheck` and frontend `npm run check` green.

## 5. Risks and known gaps

| Risk | Mitigation |
|---|---|
| CRF 12 intermediates of real camera footage are large (maybe 30-80 Mbit/s at 1080p) | Measured in §4.6; the free-space guard; intermediates are regenerable and can be evicted later. |
| A 2 GB 4K upload keeps the CPU busy for minutes | `media` concurrency 1; separate from analyze; the preview falls back to the original until the proxy is ready. |
| Startup backfill floods the queue on a big library | Jobs run one at a time; acceptable for a POC library. |
| HDR / BT.2020 sources | Known gap: converted as if BT.709 (colours may shift). |
| Slow-motion above 120 fps | Known gap: the intermediate is 60 fps. |

## 6. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| A3-a | Where layer status lives | New table `asset_media` (mirrors `asset_analyses`) | user, 2026-12-01 |
| A3-b | Which job makes them | New job kind `media`, concurrency 1, started next to `analyze` as its own task | user, 2026-12-01 |
| A3-c | Existing assets | Startup backfill of missing/interrupted layers; version bumps don't rebuild | user, 2026-12-01 |
| A3-d | Intermediate encoding | H.264 CRF 12, no B-frames, 1 s GOP, CFR from source time 0; 16-bit PCM WAV aligned to source time 0 | user, 2026-12-01 (G8, GOP stated in seconds) |
| A3-e | Proxy encoding | Shorter side 540 (no upscale), 0.5 s GOP, AAC 128k | user, 2026-12-01 (G14) |
| A3-f | Preview uses the proxy now (closes D1) | Yes, the simple version: chosen per clip load, no mid-clip reload, `unplayable` per URL | user, 2026-12-01 |
| A3-g | Free-space guard | Fail a layer below 5 GiB free (`MEDIA_MIN_FREE_BYTES`) | user, 2026-12-01 |
| A3-h | Absurd frame rates | Above 120 fps → 60 fps intermediate | user, 2026-12-01 |
