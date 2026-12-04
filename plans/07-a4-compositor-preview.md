# 07-A4: Editor preview on the compositor

Status: **draft spec** (2026-12-04). Prerequisite: [07-a4-0](07-a4-0-preview-proxy-v2.md) (frame-exact proxies, `preview_facts`) is implemented. All decisions in §6 (D1-D17) are confirmed by the user (2026-12-04). A readiness goldfish test of A4's scope (2026-12-04) produced the decision list. §4 written 2026-12-04; **next:** goldfish test of this spec.

Read first: root [AGENTS.md](../AGENTS.md); [frontend/AGENTS.md](../frontend/AGENTS.md); `frontend/src/features/AGENTS.md`, `features/preview/AGENTS.md`, `features/timeline/AGENTS.md`, `features/editor/AGENTS.md`, `frontend/src/shared/AGENTS.md`, `frontend/src/test/AGENTS.md`, `frontend/e2e/AGENTS.md`; `compositor/AGENTS.md`, `renderer/AGENTS.md`; [07-foundations.md](07-foundations.md) §2, §5, §6; [07-a2-compositor-renderer.md](completed/07-a2-compositor-renderer.md) §2.4, §2.5; [07-a4-0](07-a4-0-preview-proxy-v2.md); [05-playhead-scrubbing.md](completed/05-playhead-scrubbing.md); DECISIONS 018-020.

## 1. Problem

The editor preview is a second implementation of what the export draws: two `<video>` elements swapped at cuts on the **main track only** (`features/preview/usePlaybackEngine.ts`, `scheduler.ts`), with text as DOM overlays. Since A2, exports are drawn by the compositor (`sceneAt`, `draw`, `audioPlan`) and documents can hold several video tracks, overlay tracks and audio tracks. The preview cannot show upper tracks or audio tracks, and its text layout and frame choice can differ from the export.

**Goal:** the preview draws every frame with the same compositor as the export: layered video tracks, all overlay text, the audio mix. When paused or scrubbing it shows **exactly** the frame the export would show at that time; during playback it stays within the budgets in §5.

## 2. Technical plan (decided parts)

1. **One canvas, drawn by the compositor.** The preview stage is a `<canvas>`. For output frame `n`: `layers = sceneAt(doc, n, facts)`, then `draw(layers, frameSource, ctx, W, H)`. Text is drawn by the compositor's text drawing, not the DOM.
2. **Facts come from `AssetOut.preview_facts`** (A4.0), keyed by asset id. Same rate, frame numbering and size as the export's facts.
3. **Two frame sources behind the compositor's `FrameSource` interface:**
   - **paused / scrubbing:** WebCodecs decoding of the **v2 proxy** (frame-addressable since A4.0), exact;
   - **playing:** a pool of `<video>` (and `<audio>`) elements playing proxies, drawn each animation frame.
4. **Audio:** WebAudio graph built from `audioPlan` (§6 D14).
5. **Acceptance is measured on pixels** (§5), with a **frame-numbered test clip**: every frame shows its own index as a pattern of black and white blocks, so a test reads the canvas and knows exactly which source frame is on screen.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Keep the two-`<video>` preview and add DOM layers for upper tracks | A second compositing implementation that drifts from the export (07 principle 1). |
| Render previews on the server with the A2 renderer | Seconds per edit, server CPU per edit; rejected in backend AGENTS.md (Preview, option B). |
| WebCodecs for playback too | Decoding N layers at 60 fps in JavaScript is heavier than `<video>`; `<video>` is the browser's optimized path (07 §6). |

## 4. Detailed implementation

Steps are in build order. Each step leaves `npm run check` green in every workspace; steps 1-3 change no user-visible behaviour.

### 4.1 `compositor/`: shared media reading and the font (D5, D6, D16)

| Where | Change |
|---|---|
| `compositor/src/media/track.ts` (new) | `interface SampleInfo { timestampUs: number; durationUs: number; isKey: boolean; offset: number; size: number }`. `interface Track { config: VideoDecoderConfig; samples: readonly SampleInfo[]; chunks(from: number, to: number): Promise<EncodedVideoChunk[]> }` (samples `[from, to)`). Pure `keyframeAtOrBefore(samples, us) -> index` (last key sample with `timestampUs <= us`, else 0). `class MediaReadError(code, message)` with codes `media_unavailable`, `decode_failed` (replaces the page's `RenderPageError` for these two codes; the renderer page maps it to the same strings). |
| `compositor/src/media/demux.ts` (moved from `renderer/page/reader.ts`) | Two ways to open a `Track`, sharing one mp4box sample-table parser: **`demuxWhole(url)`**: today's `demux` (one GET of the whole file; `chunks` slices memory). **`demuxRanged(url, fetchFn = fetch)`**: GET `Range: bytes=0-1048575`; walk the top-level boxes (`size`, `type`; 64-bit `largesize` when `size == 1`) until `moov` is complete, fetching the rest of `moov` with one more range request if it is cut; feed `ftyp`+`moov` to mp4box, read the first video track's sample table (`file.getTrackById(id).samples`: `offset`, `size`, `cts`, `duration`, `is_sync`, `timescale`) into `SampleInfo`s; **no `mdat` is read at open**. `chunks(from, to)` fetches **one** range `[samples[from].offset, last.offset + last.size)` (audio samples interleaved in between are fetched and ignored) and slices it. A response that is not `206` for a range request → `MediaReadError('media_unavailable', 'server ignored Range')`. Files must be faststart (all A3/A4.0 layers are: `-movflags +faststart`). |
| `compositor/src/media/reader.ts` (moved) | The page's `Reader`, unchanged in behaviour, now over `Track.chunks`: on `seek(us)` it sets `next = keyframeAtOrBefore(...)`; feeding pulls chunks in GOP-sized batches (`chunks(next, nextKey)`) instead of indexing a preloaded array. Timestamps come from `samples`, so keyframe search needs no data. |
| `compositor/src/media/index.ts` (new) | Re-exports the three files. **Not** re-exported from `src/index.ts`: consumers import `@editor/compositor/media`, so pure-logic users don't pull in mp4box. |
| `compositor/assets/DejaVuSans.ttf`, `compositor/assets/DejaVu-LICENSE` (new) | The font file, copied from the `fonts-dejavu-core` package (version 2.37), with its licence text. |
| `compositor/src/font.ts` (new) | `loadFont(url: string): Promise<void>`: `new FontFace('DejaVu Sans', \`url(${url})\`)`, `load()`, `document.fonts.add`, await `document.fonts.ready` (today's page `loadFont`, moved). Exported from `src/index.ts`. |
| `compositor/package.json` | `exports`: add `"./media": "./src/media/index.ts"`, `"./DejaVuSans.ttf": "./assets/DejaVuSans.ttf"`. Move `mp4box` (`0.5.3`) from the renderer to the compositor's `dependencies`; move `page/mp4box.d.ts` to `compositor/src/media/`. |
| `compositor/test/media.test.ts` (new) | Node tests, no WebCodecs: `keyframeAtOrBefore` table (before first sample, exactly on a key, between keys, after last); box walking table on hand-built byte arrays (moov inside the first MiB, moov cut at the MiB edge → second request, 64-bit size, missing moov → `decode_failed`); `demuxRanged` with a fake `fetchFn` that serves a real faststart MP4 fixture (≤ 100 KB, generated once and checked in as `compositor/test/fixtures/tiny.mp4`, 10 frames, 2 GOPs): sample count/keys/timestamps match `demuxWhole`, `chunks(3, 7)` makes exactly one range request with the expected bytes, a `200` reply to a range → `media_unavailable`. |

### 4.2 Renderer uses the shared code (D5, D16; ranges wait for A5 per D6)

| Where | Change |
|---|---|
| `renderer/page/reader.ts` | Deleted. `main.ts` imports `demuxWhole`, `Reader`, `MediaReadError` from `@editor/compositor/media` and `loadFont` from `@editor/compositor`; `ClipFrames` calls `demuxWhole` (unchanged behaviour until A5). The error mapping keeps the job error codes (`media_unavailable`, `decode_failed`). |
| `renderer/src/server.ts` | `/fonts/DejaVuSans.ttf` serves the compositor's file: `FONT = process.env.FONT_FILE ?? fileURLToPath(import.meta.resolve('@editor/compositor/DejaVuSans.ttf'))`. |
| `renderer/Dockerfile` | Drop `fonts-dejavu-core`. Check that the image build copies `compositor/assets/`. The backend image is not changed in A4. |
| Check | Rerun the A2 parity test (`backend/tests/render_service/test_parity.py`): still 5/5 within 16 — proves the move changed nothing. |

### 4.3 Wiring and types (D7)

| Where | Change |
|---|---|
| `frontend/package.json` | `"dependencies": { "@editor/compositor": "*" }`. `gen:api` becomes `node ../scripts/gen-api.mjs`. |
| `scripts/gen-api.mjs` (repo root, new) | Runs `openapi-typescript` once against `${API_URL:-http://localhost:8000}/openapi.json` (same flags as today) and writes the result to **both** `frontend/src/shared/api/schema.d.ts` and `compositor/src/schema.d.ts`. The compositor's own `gen:types` script is removed; its AGENTS.md points to `npm run gen:api -w frontend`. |
| `frontend/src/shared/api/schema.test.ts` (new) | Reads both files (`node:fs`) and expects identical text, with a message naming `npm run gen:api`. |
| `frontend/vite.config.ts` | Nothing unless Vite fails to resolve the workspace TS entry; if it does, add `optimizeDeps.exclude: ['@editor/compositor']` and record that in frontend/AGENTS.md. |
| `frontend/.oxlintrc.json` | No change: `@editor/compositor` is a package, not a feature; the preview feature is the only importer (convention, stated in `features/preview/AGENTS.md`). |

### 4.4 Preview engine: pure units (D9, D11, D12, D13, D17)

All in `frontend/src/features/preview/`, each with a table-driven `*.test.ts`:

| File | Contract |
|---|---|
| `facts.ts` | `previewFacts(assets: Asset[]) -> { facts: Facts; notReady: ReadonlySet<string> }`. Ready asset (`preview_facts` non-null) → its facts. Not ready → **stand-in facts** `{rate_num: 1, rate_den: 1, frame_count: 1, width: evenDown(asset.width), height: evenDown(asset.height), has_video: asset.has_video, has_audio: false}` and its id in `notReady`. This keeps `sceneAt` unchanged (no `CompositorError`): the layer gets the right rectangle and the frame source draws the placeholder there; `has_audio: false` keeps it out of `audioPlan`. Assets missing from the list entirely (deleted, still loading) are left out; the engine draws nothing until the asset query has loaded. |
| `frames.ts` | `previewFrame(doc, ms, playing) -> number`: `n = frameAt(ms, fps)` (the compositor's `frameAt`, identical to `shared/lib/time.ts`); when **not** playing, clamp to `[0, durationFrames(doc) − 1]` (D13); when playing, the caller stops at `durationFrames`. Empty document → `-1` (draw black). |
| `pool.ts` | `poolPlan(doc, facts, ms, opts = {cap: 6, preloadMs: 2000}) -> { slots: Slot[]; overflow: ReadonlySet<string> }`. `Slot = { key: string; assetId: string; element: 'video' \| 'audio'; clipIds: string[]; active: boolean; seekMs: number }`. Candidates: every clip active at `ms` (video tracks bottom to top, then audio tracks in list order) and every clip starting in `(ms, ms + preloadMs]`. **Runs**: consecutive clips on one track with the same asset where `next.timeline_start_ms == prev end` and `next.source_in_ms == prev.source_out_ms` share one slot (`key` = first clip id of the run). `element` is `audio` for clips on audio tracks and for assets with `has_video: false`, else `video` (a video slot also carries that clip's sound, D14). Active slots take the cap first, in the order above; preloads fill what is left, earliest start first. Active clips beyond the cap go to `overflow`. `seekMs` = the source time the slot should be at for `ms` (for preloads: the clip's `source_in_ms`). |
| `drift.ts` | `driftAction(expectedSourceMs, elementMs, seeking) -> 'ok' \| 'reseek' \| 'hold'`: `seeking` → `hold`; `abs(diff) > 100` → `reseek`; else `ok`. |
| `clock.ts` | `class PlaybackClock(now: () => number)` (`now` = `audioContext.currentTime * 1000`, injected so tests use a fake): `start(fromMs)`, `ms()`, `hold()`, `resume()`, `stop()`. While held, `ms()` stays fixed; `resume` continues from it. |
| `stall.ts` | `stallDecision(readyStates: number[], stalledSinceMs: number \| null, nowMs) -> { hold: boolean; stalledSinceMs: number \| null }`: any active element below `HAVE_FUTURE_DATA` (3) for more than 100 ms → hold; all ≥ 3 → release (D8). |

Deleted: `scheduler.ts`, `scheduler.test.ts`, `usePlaybackEngine.ts` (D17). `source.ts` keeps only `proxyUrl(assetId)` (`assetProxyUrl`); `previewSrc` and its original-file fallback are removed (D12: no fallback to originals). `source.test.ts` is updated.

### 4.5 Preview engine: browser units

| File | Contract |
|---|---|
| `decoderFrames.ts` | `class DecoderFrames implements FrameSource` (paused/scrubbing, exact). Per asset: `demuxRanged(proxyUrl(assetId))`, cached as a promise (dropped when that asset's `preview_facts` change identity, i.e. a rebuilt proxy). Per **clip**: one `Reader` (as in the renderer; never per asset). `frame(layer)`: asset in `notReady` → the "Preparing preview…" placeholder; else `reader.frameAt(us)` with `us = round(sourceFrame × 1e6 × rate_den / rate_num)`. After each completed draw, readers of clips not in that scene are closed. A per-draw generation number lets a newer paused draw discard an older one still decoding (only the latest request paints). |
| `seekFrames.ts` | `class SeekFrames implements FrameSource`, used when `typeof VideoDecoder === 'undefined'` (D12): per clip a hidden `<video>` on the proxy; `frame` sets `currentTime = (sourceFrame + 0.5) / rate` and resolves on `requestVideoFrameCallback` (or `seeked` where rVFC is missing). The stage shows a small "Approximate preview" badge while this source is in use. |
| `elementPool.ts` | Owns the media elements for playback. `sync(plan: PoolPlan)`: create/reuse elements by slot `key` (`<video muted=false playsInline preload="auto">` or `<audio>`), set `src = proxyUrl(assetId)`, seek preloads to `seekMs`, remove elements whose key left the plan. Elements live in one container `div` inside the stage, each **1×1 px, `opacity: 0`, `pointer-events: none`** (D11; **spike first**: confirm in Chrome that such elements keep decoding and that `drawImage` from them gives current frames; if not, use full-size `opacity: 0.01` behind the canvas and update D11). Per element: last `requestVideoFrameCallback` `mediaTime`; while `seeking`, it keeps the last presented frame as a `VideoFrame` copy (`new VideoFrame(video)`, closed when replaced) so `draw` holds the last good picture (D10). |
| `elementFrames.ts` | `class ElementFrames implements FrameSource` (playing). `frame(layer)`: overflow clip → "Too many layers to play live" placeholder; not-ready asset → "Preparing preview…" placeholder; otherwise the slot's element, or its held `VideoFrame` while seeking. Each animation frame, for every active video slot, `driftAction(expected, rVFC mediaTime ms, seeking)`; `reseek` sets `currentTime`. |
| `placeholder.ts` | `placeholder(text, w, h) -> OffscreenCanvas` (dark grey, centred `text` in DejaVu Sans), cached by `(text, w, h)`. |
| `audioGraph.ts` | Created on the first Play (user gesture; `new AudioContext({ sampleRate: SAMPLE_RATE })`, `resume()`). Per element: one `MediaElementAudioSourceNode` (created once per element, cached in a `WeakMap`; an element can only have one) → one `GainNode` per element → master `GainNode` → destination. Each animation frame the element's gain = the `gain` of the `audioPlan` entry of the clip currently playing in it (constant now; phase B adds curves here), 0 when none. Master gain is 0 whenever not playing (paused or scrubbing; D14). Video elements are not muted; their sound goes only through the graph. |
| `usePreviewEngine.ts` | `usePreviewEngine(canvas, doc, assets)`. **Paused**: on change of document, playhead, facts, canvas size, `fontReady`, or an asset's proxy status, draw `previewFrame(doc, playheadMs, false)` with `DecoderFrames` (or `SeekFrames`). **Play**: create/resume the audio context; `clock.start(playheadMs)`; each `requestAnimationFrame`: `ms = clock.ms()`; `poolPlan` → `elementPool.sync`; stall check (D8: `clock.hold()` and a "Buffering…" badge while held); `sceneAt(doc, previewFrame(doc, ms, true), facts)` → `draw` with `ElementFrames`; `setPlayhead(ms)` (the store stays the single playhead, so the timeline follows); at `ms ≥ endMs(doc)` stop and set the playhead to the end. Starting play pauses all paused-mode readers (closed after 5 s idle). A user seek while playing (store playhead changed by something other than the engine) restarts the clock there and re-syncs the pool. Plan 05's "scrub pauses playback" stays in the timeline code, unchanged. |
| `Preview.tsx` | Replaces the two `<video>`s and `TextOverlay` with one `<canvas>` sized to the fitted stage (existing letterbox maths). Backing store `round(stage × devicePixelRatio)`, capped at the project size (D15); the context gets `setTransform(backing / W, 0, 0, backing / H, 0, 0)` before `draw(..., W, H)` so all drawing is in project units. Repaint triggers include `ResizeObserver` and DPR changes (`matchMedia('(resolution: …dppx)')`). `fontReady`: `loadFont(fontUrl)` once at module load (`import fontUrl from '@editor/compositor/DejaVuSans.ttf?url'`); until it resolves, paused draws wait (text never appears in a fallback font). The canvas has `aria-label="Preview"` and `data-frame={n}` (the output frame last drawn; tests use it to wait for a draw). Transport unchanged. |

### 4.6 Test fixture and acceptance tests (§5)

| Where | Change |
|---|---|
| `backend/tests/support/media.py` | `make_numbered_clip(path, *, rate: str, frames: int, vfr: bool = False, size=(640, 360), audio=True)`: frame `i` shows `i` as **16 bits**, left to right, as 16 equal-width black (0) / white (1) vertical bars over the top half of the picture; the bottom half is mid grey. FFmpeg: `color=gray:s=…:r=…`, `geq` on the frame number `N` (`lum = if(lt(Y, H/2), 255*mod(floor(N/pow(2, 15-floor(X*16/W))), 2), 128)`), libx264 CRF 18, plus a 440 Hz sine when `audio`. `vfr=True` applies the same irregular `setpts` as `make_vfr_clip` (A4.0). Unit test: decode frames 0, 1, 2, 255, 1000 with FFmpeg and read the bars back (`read_frame_number(rgb, w, h)` helper, threshold 128 on the centre of each bar). |
| `frontend/e2e/global-setup.ts` | Also makes `data/e2e/numbered-30.mp4` (30 fps, 180 frames), `numbered-2997.mp4` (30000/1001, 180), `numbered-vfr.mp4` (180) and `numbered-60.mp4` (60 fps, 240) by running `python -m tests.support.make_e2e_media /data/e2e` in the backend container (a small `__main__` added to the support package that calls `make_numbered_clip`). Skips files that already exist. |
| `frontend/e2e/support/frameNumber.ts` (new) | `readFrameNumber(page): Promise<number>`: copies the preview canvas (`getImageData`) and decodes the 16 bars (same thresholds) from the **video layer's rectangle** (computed by `containRect` from the clip's facts). |
| `frontend/e2e/preview.spec.ts` (new) | V1, V3, V4, V5, V6 as in §5. Projects are built through the API (upload, `add_clip`, `split_clip`, …) to keep the UI out of the setup. Expected frames come from importing `sceneAt` from `@editor/compositor` in the test with the asset's `preview_facts`. V4 samples `data-frame` and the decoded number on every `requestAnimationFrame` for 2 s via `page.evaluate`. V5 measures `performance.now()` from setting the playhead (through the store's test hook already used by plan 05's test) to `data-frame` changing. V6 inspects the engine's debug hook `window.__previewAudio` (exposed only when `import.meta.env.MODE !== 'production'`): gain node count and values, `context.state`. |
| `frontend/e2e/preview-parity.spec.ts` (new) | V2: the A2 parity cases (`compositor/cases/` documents) uploaded and built through the API; export through the API; extract the same frames from the export with FFmpeg in the backend container (`ffmpeg -ss … -frames:v 1 -f rawvideo`); compare with the canvas at project resolution (the test sets `devicePixelRatio` and a viewport so the backing store equals the project size); A2 tolerance 16. |
| Unit tests | The tables in 4.1 and 4.4; `Preview.test.tsx` updated: renders a canvas, shows "Preparing preview…" for a not-ready asset (canvas mocked by a fake 2D context recording `fillText`), no `<video>` while paused. |

### 4.7 Docs and records

`compositor/AGENTS.md` (media/ and font), `renderer/AGENTS.md` (shared reader, font source), `frontend/AGENTS.md` (compositor dependency, `gen:api` writes two files), `features/preview/AGENTS.md` (rewritten: canvas, two frame sources, pool, audio graph, gotchas incl. the spike result), `frontend/e2e/AGENTS.md` (numbered fixtures, `readFrameNumber`), `backend/tests/support/AGENTS.md` (`make_numbered_clip`), `07-foundations.md` §6 (preview as built), `07-execution.md` tracker, `DECISIONS.md` **026** (range-request reader in the compositor; renderer switches in A5), **027** (AudioContext master clock with a 100 ms buffering hold), **028** (one font file in the compositor for both hosts), **029** (stand-in facts for not-ready assets instead of a tolerant `sceneAt`). Results: `plans/results/07-a4-compositor-preview-<date>.md` with V1-V7 outcomes, measured V4 coverage/drift and V5 latency, and the D11 spike outcome.

## 5. Acceptance criteria and tests (decided: D3)

| # | Check | How |
|---|---|---|
| V1 | **Paused frames are exact** | Playwright, frame-numbered clip (constant 30 fps, 29.97 fps and a variable-rate source, all through A4.0 proxies): seek to a table of times including 0, mid-clip, both sides of a cut and the very last frame; read the canvas; the decoded frame index must equal the source frame `sceneAt` gives for that time. No tolerance. |
| V2 | **Layers match the export** | The A2 parity cases (two video tracks with the upper clip pillarboxed; text with background) created through the API; compare preview canvas colours to the same frames of the compositor export, A2 tolerance (16 per channel, DECISIONS 022). |
| V3 | **Scrubbing (plan 05)** | Drag the playhead: the decoded frame index changes during the drag and equals the expected frame on release; plan 05's frame snapping and "scrub pauses playback" still hold. |
| V4 | **Playback quality** | Play 2 s of the 60 fps frame-numbered clip with two 1080p-project layers: at least 90 % of expected frame indices appear, and the median drift between the shown frame and the clock is at most 1 frame. |
| V5 | **Paused latency** | Paused frame shown within 150 ms of a seek (median over the V1 table). |
| V6 | **Audio smoke** | One gain node per active clip with the gain from `audioPlan`; the audio context runs during playback and is silent while scrubbing. No level measurement in the browser. |
| V7 | **No regression** | Frontend `check`/`build`, e2e (`editor.spec.ts`) and the existing scrub test pass. |

Budget numbers (V4, V5) are starting points; record measured values in `plans/results/`.

## 6. Decisions

| # | Topic | Choice | Source |
|---|---|---|---|
| D1 | Frame-exact proxies | A4.0 proxy v2 | user, 2026-12-04 |
| D2 | Facts in the browser | `preview_facts` from A4.0 | user, 2026-12-04 |
| D3 | Acceptance | Frame-numbered clip, pixel checks V1-V7 | user, 2026-12-04 |
| D4 | A2 prerequisites | Done on the A2 branch (AGENTS.md for compositor/renderer, regenerated types) | user, 2026-12-04 |
| D5 | Where the demuxer/reader lives | Move `demux` + `Reader` from `renderer/page/` into `compositor/` (with `mp4box`); both hosts import it; their `FrameSource`s stay host-specific | user, 2026-12-04 |
| D6 | Whole files or ranges | Range requests in the shared reader (moov first, then sample byte ranges); A4 owns DECISIONS 020's "streaming before A5"; the renderer switches to it in A5 | user, 2026-12-04 |
| D7 | Package wiring and types | `frontend` depends on `"@editor/compositor": "*"`; one `npm run gen:api` writes both generated `schema.d.ts` files, and a test fails if they differ | user, 2026-12-04 |
| D8 | Master clock and stalls | `AudioContext.currentTime` drives playback; if any active layer can't play (`readyState < HAVE_FUTURE_DATA`) for more than 100 ms, the clock holds ("buffering") until all can | user, 2026-12-04 |
| D9 | ms ↔ frame | The playhead stays in ms; `n` = the compositor's own ms→frame rounding (same as the export); source frames from `layer.sourceFrame` (segment-relative, DECISIONS 018) | user, 2026-12-04 |
| D10 | Drift and the frame shown | Track the shown frame with `requestVideoFrameCallback`; re-seek a video more than 100 ms off; hold the last good frame while an element seeks. The foundations' "≤ 1 frame" becomes the V4 median target | user, 2026-12-04 |
| D11 | Pool policy | At most 6 media elements (active + preload); preload the next clip on each track within 2 s; reuse an element across adjacent clips of the same asset whose source is continuous (e.g. both halves of a split); beyond the cap a layer shows a "too many layers to play live" placeholder; hidden elements stay in the DOM at 1×1 px with opacity 0 (spike: confirm Chrome keeps decoding them) | user, 2026-12-04 |
| D12 | Proxy not ready / no WebCodecs | Proxy not ready (`preview_facts` null): that layer draws a "Preparing preview…" placeholder; no fallback to originals. No `VideoDecoder`: paused frames come from a `<video>` seek with `requestVideoFrameCallback` (approximate, marked). Supported: current Chrome/Edge; Safari and Firefox best effort; e2e on Chromium | user, 2026-12-04 |
| D13 | Paused at the very end | Keep today's behaviour: the last frame is shown (the frame index is clamped to `durationFrames − 1` when paused at the end) | user, 2026-12-04 |
| D14 | Audio graph | `MediaElementAudioSourceNode` on the pooled elements (`<audio>` for audio-only `.m4a` proxies) → one `GainNode` per clip (constant gain from `audioPlan` now, curve-ready for phase B) → master; silent while scrubbing; the context is created and resumed on the first Play | user, 2026-12-04 |
| D15 | Canvas resolution | Backing store = stage size × `devicePixelRatio`, capped at the project size; `draw` in project units with a scale transform; repaint on document, playhead, resize, font load and media-status changes | user, 2026-12-04 |
| D16 | Font parity | Ship `DejaVuSans.ttf` inside `compositor/` and load it with `FontFace` in both hosts (the renderer stops using the system copy), so preview and export use the identical font file; draw text only after the font has loaded | user, 2026-12-04 |
| D17 | Old preview code | Delete `usePlaybackEngine.ts`, `scheduler.ts` and its test; keep `source.ts` only for proxy URLs. New pure, tested units: ms→frame for the preview, the pool plan for a time window, the drift decision | user, 2026-12-04 |
