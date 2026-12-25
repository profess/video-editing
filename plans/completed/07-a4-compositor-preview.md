# 07-A4: Editor preview on the compositor

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | See legacy narrative below and [phase tracker](../07-execution.md#6-tracker); no review revision is recorded. |
| blocked_by | none |
| next_action | Record the Firefox/Safari manual check still open in the legacy status. |

Status: **implemented** (2026-12-05; manual check open: preview in Firefox and Safari, D12 best effort). Implementation baseline: A4.0 at `9e04687` ([07-a4-0](07-a4-0-preview-proxy-v2.md)), which includes completed A2 and both generated schemas with `preview_facts`. All decisions in §6 (D1-D17) are confirmed by the user (2026-12-04); the goldfish review is done. The module layout and a few test mechanics differ from §4 as recorded in §4.8. Results: [2026-12-04](../results/07-a4-compositor-preview-2026-12-04.md) (with the 2026-12-05 completion section). Moved to `plans/completed/` on 2026-12-05 at the user's request; **open:** manual preview check in Firefox and Safari.

Read first: root [AGENTS.md](../../AGENTS.md); [frontend/AGENTS.md](../../frontend/AGENTS.md); `frontend/src/features/AGENTS.md`, `features/preview/AGENTS.md`, `features/timeline/AGENTS.md`, `features/editor/AGENTS.md`, `frontend/src/shared/AGENTS.md`, `frontend/src/test/AGENTS.md`, `frontend/e2e/AGENTS.md`; `compositor/AGENTS.md`, `renderer/AGENTS.md`; [07-foundations.md](../07-foundations.md) §2, §5, §6; [07-a2-compositor-renderer.md](07-a2-compositor-renderer.md) §2.4, §2.5; [07-a4-0](07-a4-0-preview-proxy-v2.md); [05-playhead-scrubbing.md](05-playhead-scrubbing.md); DECISIONS 018-020.

## 1. Problem

The editor preview is a second implementation of what the export draws: two `<video>` elements swapped at cuts on the **main track only** (`features/preview/usePlaybackEngine.ts`, `scheduler.ts`), with text as DOM overlays. Since A2, exports are drawn by the compositor (`sceneAt`, `draw`, `audioPlan`) and documents can hold several video tracks, overlay tracks and audio tracks. The preview cannot show upper tracks or audio tracks, and its text layout and frame choice can differ from the export.

**Goal:** the preview draws every frame with the same compositor as the export: layered video tracks, all overlay text, the audio mix. When paused or scrubbing it shows **exactly** the frame the export would show at that time; during playback it stays within the budgets in §5.

## 2. Technical plan (decided parts)

1. **One canvas, drawn by the compositor.** The preview stage is a `<canvas>`. For output frame `n`: `layers = sceneAt(doc, n, facts)`, then `draw(layers, frameSource, ctx, W, H)`. Text is drawn by the compositor's text drawing, not the DOM.
2. **The preview host supplies ready proxy facts** from `AssetOut.preview_facts` (A4.0). It builds a temporary compositor input from playable clips and all text items. The original document supplies the transport duration and positions. An unavailable picture leaves the layers below it visible, and unavailable audio contributes silence. The editor identifies affected assets beside the canvas.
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
| Give pending assets stand-in facts or make the shared compositor tolerant | Stand-in facts misrepresent the asset and can make `audioPlan` throw on an audio track. Filtering in the preview host keeps the availability policy local and preserves strict validation for export. |

## 4. Detailed implementation

Steps are in build order. Each step leaves `npm run check` green in every workspace; steps 1-3 change no user-visible behaviour.

### 4.1 `compositor/`: shared media reading and the font (D5, D6, D16)

| Where | Change |
|---|---|
| `compositor/src/media/track.ts` (new) | `interface SampleInfo { timestampUs: number; durationUs: number; isKey: boolean; offset: number; size: number }`. `interface Track { config: VideoDecoderConfig; samples: readonly SampleInfo[]; chunks(from: number, to: number): Promise<EncodedVideoChunk[]> }` (samples `[from, to)`). Pure `keyframeAtOrBefore(samples, us) -> index` (last key sample with `timestampUs <= us`, else 0). `class MediaReadError(code, message)` with codes `media_unavailable`, `decode_failed` (replaces the page's `RenderPageError` for these two codes; the renderer page maps it to the same strings). |
| `compositor/src/media/demux.ts` (moved from `renderer/page/reader.ts`) | Two ways to open a `Track`, sharing one mp4box sample-table parser: **`demuxWhole(url)`**: today's `demux` (one GET of the whole file; `chunks` slices memory). **`demuxRanged(url, fetchFn = fetch)`**: GET `Range: bytes=0-1048575`; walk the top-level boxes (`size`, `type`; 64-bit `largesize` when `size == 1`) until `moov` is complete, fetching the rest of `moov` with one more range request if it is cut; feed `ftyp`+`moov` to mp4box, read the first video track's sample table (`file.getTrackById(id).samples`: `offset`, `size`, `cts`, `duration`, `is_sync`, `timescale`) into `SampleInfo`s; the bounded startup prefix can contain `mdat` bytes, but opening only parses metadata and fetches no additional sample bytes. `chunks(from, to)` fetches **one** range `[samples[from].offset, last.offset + last.size)` (audio samples interleaved in between are fetched and ignored) and slices it. A response that is not `206` for a range request → `MediaReadError('media_unavailable', 'server ignored Range')`. Files must be faststart (all A3/A4.0 layers are: `-movflags +faststart`). |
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
| Check | Rerun the A2 parity test (`backend/tests/render_service/test_parity.py`): all five cases must pass, including the existing per-channel RGB tolerance checks where applicable. |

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
| `facts.ts` | `previewInput(doc, assets, assetsLoaded) -> { playableDoc, facts, unavailable }`. The preview host is the React preview engine that obtains proxy frames, calls the compositor, and presents the result. Before the initial asset list resolves, referenced assets are preparing. After a successful list response, an absent referenced asset is missing. For listed assets, a failed proxy is failed, a ready proxy with non-null `preview_facts` is playable, and other cases are preparing. Keep actual asset capabilities in the facts. Preserve settings, track order, clip IDs and positions, and every overlay item in `playableDoc`. Filter unavailable clips from video and audio tracks. Keep `unavailable` keyed by asset ID with status and display name when available. |
| `frames.ts` | `previewFrame(doc, ms)` returns `-1` for an empty document. Otherwise it clamps `frameAt(ms, fps)` to the final valid output frame in both modes. Transport ends at `endMs(doc)` independently of frame rounding. |
| `pool.ts` | `poolPlan(playableDoc, facts, n, opts = {cap: 6, preloadMs: 2000})` returns slots and active overflow clip IDs. A slot carries its run key, asset ID, element kind, current or preloaded clip ID, and target source time. Select active clips using the frame bounds below, video tracks bottom to top followed by audio tracks in list order. For each track consider only the first future clip within the lookahead, measured from frame `n` to its snapped start. Prioritize active slots, then preloads by start frame and track order. Consecutive clips on the same track with the same asset and continuous source and timeline ranges share one element, keyed by the first clip. An audio track uses an audio element. |
| `drift.ts` | `driftAction(expectedSourceMs, elementMs, seeking) -> 'ok' \| 'reseek' \| 'hold'`: `seeking` → `hold`; `abs(diff) > 100` → `reseek`; else `ok`. |
| `clock.ts` | `class PlaybackClock(now: () => number)` (`now` = `audioContext.currentTime * 1000`, injected so tests use a fake): `start(fromMs)`, `ms()`, `hold()`, `resume()`, `stop()`. While held, `ms()` stays fixed; `resume` continues from it. |
| `stall.ts` | `stallDecision(readyStates: number[], stalledSinceMs: number \| null, nowMs) -> { hold: boolean; stalledSinceMs: number \| null }`: any active element below `HAVE_FUTURE_DATA` (3) for more than 100 ms → hold; all ≥ 3 → release (D8). |

**Availability and timing.** Use `playableDoc` and its facts for `sceneAt`, `audioPlan`, and pool planning. Use the original document for the playhead, frame selection, and end time. The preview graph consumes the filtered audio entries. If it needs the total sample span, derive it from the original document's duration in frames. A trailing unavailable clip still occupies its original time in the transport. Unavailable clips use no pool slots and cannot hold the playback clock. When an asset becomes playable, recompute the inputs and draw or sync at the current playhead. During playback, seek the newly active element to its current source offset and let it join once it can play. The seek must not restart the clip or interrupt already playing media.

Deleted: `scheduler.ts`, `scheduler.test.ts`, `usePlaybackEngine.ts` (D17). `source.ts` keeps only `proxyUrl(assetId)` (`assetProxyUrl`); `previewSrc` and its original-file fallback are removed (D12: no fallback to originals). `source.test.ts` is updated.

### 4.5 Preview engine: browser units

| File | Contract |
|---|---|
| `decoderFrames.ts` | `class DecoderFrames implements FrameSource` (paused/scrubbing, exact). Per asset: `demuxRanged(proxyUrl(assetId))`, cached as a promise (dropped when that asset's `preview_facts` change identity, i.e. a rebuilt proxy). Per **clip**: one `Reader` (as in the renderer; never per asset). `frame(layer)`: `reader.frameAt(us)` for the playable layer with `us = round(sourceFrame × 1e6 × rate_den / rate_num)`. The draw controller below owns reader access and releases readers outside the current scene after outstanding work settles. |
| `seekFrames.ts` | `class SeekFrames implements FrameSource`, used when `typeof VideoDecoder === 'undefined'` (D12): per clip a hidden `<video>` on the proxy; `frame` sets `currentTime = (sourceFrame + 0.5) / rate` and resolves on `requestVideoFrameCallback` (or `seeked` where rVFC is missing). The stage shows a small "Approximate preview" badge while this source is in use. |
| `elementPool.ts` | Owns the media elements for playback. `sync(plan: PoolPlan)`: create/reuse elements by slot `key` (`<video muted=false playsInline preload="auto">` or `<audio>`), set `src = proxyUrl(assetId)`, seek preloads to `seekMs`, remove elements whose key left the plan. Elements live in one container `div` inside the stage, each **1×1 px, `opacity: 0`, `pointer-events: none`** (D11; **spike first**: confirm in Chrome that such elements keep decoding and that `drawImage` from them gives current frames; if not, use full-size `opacity: 0.01` behind the canvas and update D11). Per element: last `requestVideoFrameCallback` `mediaTime`; while `seeking`, it keeps the last presented frame as a `VideoFrame` copy (`new VideoFrame(video)`, closed when replaced) so `draw` holds the last good picture (D10). |
| `elementFrames.ts` | `class ElementFrames implements FrameSource` (playing). `frame(layer)`: overflow clip → "Too many layers to play live" placeholder; otherwise the slot's element, or its held `VideoFrame` while seeking. Each animation frame, for every active video slot, `driftAction(expected, rVFC mediaTime ms, seeking)`; `reseek` sets `currentTime`. |
| `placeholder.ts` | `placeholder(text, w, h) -> OffscreenCanvas` (dark grey, centred `text` in DejaVu Sans), cached by `(text, w, h)`. |
| `audioGraph.ts` | Created on the first Play (user gesture; `new AudioContext({ sampleRate: SAMPLE_RATE })`, `resume()`). Per element: one `MediaElementAudioSourceNode` (created once per element, cached in a `WeakMap`; an element can only have one) → one `GainNode` per element → master `GainNode` → destination. Each animation frame the element's gain = the `gain` of the `audioPlan` entry of the clip currently playing in it (constant now; phase B adds curves here), 0 when none. Master gain is 0 whenever not playing (paused or scrubbing; D14). Video elements are not muted; their sound goes only through the graph. |
| `usePreviewEngine.ts` | Owns the staged draw controller and the playback transitions below. Paused redraw triggers include document, playhead, facts, canvas size, font readiness, and proxy status. The store distinguishes external seeks from engine position updates. Plan 05 scrubbing still pauses playback. |
| `Preview.tsx` | Replaces the two `<video>`s and `TextOverlay` with one `<canvas>` sized to the fitted stage (existing letterbox maths). Backing store `round(stage × devicePixelRatio)`, capped at the project size (D15); the context gets `setTransform(backing / W, 0, 0, backing / H, 0, 0)` before `draw(..., W, H)` so all drawing is in project units. Repaint triggers include `ResizeObserver` and DPR changes (`matchMedia('(resolution: …dppx)')`). `fontReady`: `loadFont(fontUrl)` once at module load (`import fontUrl from '@editor/compositor/DejaVuSans.ttf?url'`); until it resolves, both modes may render video but omit text until the font loads; report a font failure beside the canvas. The canvas has `aria-label="Preview"` and `data-frame={n}` (the output frame last published by the draw controller). Show one status per unavailable referenced asset beside the canvas, identifying its asset name (or ID if missing) and whether it is preparing, failed, or missing. Transport controls are unchanged. |

#### Draw publication and reader ownership

The preview engine owns a visible canvas and a reusable staging canvas. Render each request into staging at the requested backing dimensions and project transform. Give each request a generation. Once drawing resolves, check that the generation, size, and playback mode are still current. In one synchronous step, copy the completed frame to the visible canvas and update `data-frame`. A stale or failed draw leaves the last published frame visible.

Run one draw at a time with one pending request. For paused scrubbing, replace the pending request with the newest seek and invalidate the older in-flight request. During playback keep the newest pending tick, but let the current draw publish while it belongs to the same uninterrupted playback session. This lets playback publish frames even when ticks arrive faster than drawing completes. Play, pause, an external seek, resize, document or media input changes, and unmount invalidate prior draws. Defer reader or held-frame disposal until the in-flight draw releases it. That serialization also prevents concurrent `frameAt` calls on a per-clip reader. Resize staging before drawing and apply new visible backing dimensions when the replacement frame is published.

#### Shared frame boundaries and playback transitions

- Read the AudioContext-based clock once per tick and use `previewFrame(originalDoc, ms)` for scene selection, pool activity, and gain selection. A clip owns frames in `[frameAt(startMs, fps), frameAt(endMs, fps))`. Skip empty snapped ranges. An active clip's source offset is the elapsed clock time since its snapped start, clamped to its source range. Preloads seek to the source in-point. A continuous run keeps its element across an internal cut and updates the current clip for gain selection.
- On Play, resume the audio context and start eligible active slots at their expected source positions. Preloads stay paused and silent. At a cut pause outgoing slots and start entrants at the expected source offset. Adjust each element's gain using the active clip's `audioPlan` entry at that same output frame. At the end stop at the original document's end time and request the final paused frame.
- If a required active slot stays below `HAVE_FUTURE_DATA` for more than 100 ms, freeze the clock, pause active elements, mute the master, and show Buffering. Keep checking readiness while held. When ready, align the slots to the held time, resume the elements and clock, and restore master gain. An exhausted element is excluded from buffering and must never restart at time zero on a playback tick. Its last picture may be held until the cut. An explicit seek back into its source may restart it.
- A proxy that becomes available mid-clip joins without holding the clock for other layers. Keep its gain at zero until it can play, then align to the current source offset and give it the current clip's gain. A media element that fails to load or rejects Play is omitted from that preview and surfaced as failed. It cannot hold the clock.
- An external seek invalidates pending frames, reanchors the clock, and resynchronizes active slots even when their keys are unchanged. Engine playhead writes only update the UI. Pause and unmount stop ticking and pause and mute pooled elements.

### 4.6 Test fixture and acceptance tests (§5)

| Where | Change |
|---|---|
| `backend/tests/support/media.py` | `make_numbered_clip(path, *, rate: str, frames: int, vfr: bool = False, size=(640, 360), audio=True)`: frame `i` shows `i` as **16 bits**, left to right, as 16 equal-width black (0) / white (1) vertical bars over the top half of the picture; the bottom half is mid grey. FFmpeg: `color=gray:s=…:r=…`, `geq` on the frame number `N` (`lum = if(lt(Y, H/2), 255*mod(floor(N/pow(2, 15-floor(X*16/W))), 2), 128)`), libx264 CRF 18, plus a 440 Hz sine when `audio`. `vfr=True` applies the same irregular `setpts` as `make_vfr_clip` (A4.0). Unit test: decode frames 0, 1, 2, 255, 1000 with FFmpeg and read the bars back (`read_frame_number(rgb, w, h)` helper, threshold 128 on the centre of each bar). |
| `frontend/e2e/global-setup.ts` | Also makes `data/e2e/numbered-30.mp4` (30 fps, 180 frames), `numbered-2997.mp4` (30000/1001, 180), `numbered-vfr.mp4` (180) and `numbered-60.mp4` (60 fps, 240) by running `python -m tests.support.make_e2e_media /data/e2e` in the backend container (a small `__main__` added to the support package that calls `make_numbered_clip`). Skips files that already exist. |
| `frontend/e2e/support/frameNumber.ts` (new) | `readFrameNumber(page): Promise<number>`: copies the preview canvas (`getImageData`) and decodes the 16 bars (same thresholds) from the **video layer's rectangle** (computed by `containRect` from the clip's facts). |
| `frontend/e2e/preview.spec.ts` (new) | V1, V3, V4, V5, V6 as in §5. Projects are built through the API (upload, `add_clip`, `split_clip`, …) to keep the UI out of the setup. Expected frames come from importing `sceneAt` from `@editor/compositor` in the test with the asset's `preview_facts`. V4 samples `data-frame` and the decoded number on every `requestAnimationFrame` for 2 s via `page.evaluate`. V5 measures `performance.now()` from setting the playhead (through the store's test hook already used by plan 05's test) to `data-frame` changing. V6 inspects the engine's debug hook `window.__previewAudio` (exposed only when `import.meta.env.MODE !== 'production'`): gain node count and values, `context.state`. |
| `frontend/e2e/preview-parity.spec.ts` (new) | V2: the A2 parity cases (`compositor/cases/` documents) uploaded and built through the API; export through the API with `EXPORT_RENDERER=compositor`; extract the same frames from the export with FFmpeg in the backend container (`ffmpeg -ss … -frames:v 1 -f rawvideo`); compare with the canvas at project resolution (the test sets `devicePixelRatio` and a viewport so the backing store equals the project size); A2 tolerance 16. |
| Unit tests | The tables in 4.1 and 4.4; `Preview.test.tsx` updated: renders a canvas, shows the preparing status beside the canvas for a pending proxy, and leaves a ready lower video layer visible when an upper proxy is unavailable, no `<video>` in initial paused WebCodecs mode. |

### 4.7 Docs and records

`compositor/AGENTS.md` (media/ and font), `renderer/AGENTS.md` (shared reader, font source), `frontend/AGENTS.md` (compositor dependency, `gen:api` writes two files), `features/preview/AGENTS.md` (rewritten: canvas, two frame sources, pool, audio graph, gotchas incl. the spike result), `frontend/e2e/AGENTS.md` (numbered fixtures, `readFrameNumber`), `backend/tests/support/AGENTS.md` (`make_numbered_clip`), `07-foundations.md` §6 (preview as built), `07-execution.md` tracker, `DECISIONS.md` **026** (range-request reader in the compositor; renderer switches in A5), **027** (AudioContext master clock with a 100 ms buffering hold), **028** (one font file in the compositor for both hosts), **029** (preview host filters unavailable clips while preserving transport timing). Results: `plans/results/07-a4-compositor-preview-<date>.md` with V1–V10 outcomes, measured V4 coverage/drift and V5 latency, and the D11 spike outcome.

### 4.8 As built (2026-12-05)

The behaviour in §4.4-4.6 is implemented; these are the differences in structure and test mechanics. Each keeps the contract's intent.

| Spec | As built |
|---|---|
| §4.4 `poolPlan(playableDoc, facts, n, opts)` | `poolPlan(playableDoc, n, ms, cap = 6, preloadMs = 2000)` (`pool.ts`): facts are not needed, `ms` gives the active source offset. Returns `{ slots, overflow }`. |
| §4.4 `previewInput(doc, assets, assetsLoaded)` | `previewInput(doc, assets \| undefined, failed)`: `undefined` assets means "not loaded yet"; `failed` holds assets whose proxy failed to load or play in the browser (shown as failed). |
| §4.4 `clock.ts` `stop()` | Not needed: Pause stops ticking; `start` re-anchors. |
| §4.5 `usePreviewEngine.ts` | `engine.ts`, a `PreviewEngine` class created by `Preview.tsx` in an effect and fed inputs with `update()`. |
| §4.5 `seekFrames.ts` | Inside `decoderFrames.ts` (`seek`), used when `VideoDecoder` is missing or rejects the proxy's config; 5 s bound per seek; resolves on `seeked`. |
| §4.5 `elementFrames.ts`, `audioGraph.ts`, `placeholder.ts` | Inside `elementPool.ts` (one owner for element, source node and gain node lifetimes). Held frames are canvas copies, not `VideoFrame`s. The overflow placeholder is one cached 320×180 canvas. |
| §4.5 `decoderFrames.ts` cache "dropped when `preview_facts` change identity" | The engine bumps a per-asset `?preview=N` URL epoch when `preview_facts` or `media.proxy` changes identity; every cache (tracks, readers, pool elements) is keyed by that URL. **Known limitation (DECISIONS 042):** a proxy rebuilt with identical facts between two asset polls is not detected (no backend revision token, and TanStack Query keeps equal objects' identity), so cached sample tables can persist until the preview remounts. |
| §4.6 `frontend/e2e/support/frameNumber.ts` | `bars()` inside `preview.spec.ts`; the oracle decodes the downloaded proxy with FFmpeg (`normalizedNumbers`). |
| §4.6 `preview-parity.spec.ts` (V2 over `compositor/cases/` documents) | One representative case in `preview.spec.ts`: a pillarboxed upper clip over a frame-numbered lower clip plus a yellow title with background; two pixel samples within 16 per channel and title glyph coverage within 0.3 % of the export. The full A2 case set stays covered on the export side by `backend/tests/render_service/test_parity.py`. |
| §4.6 V6 debug hook `window.__previewAudio` | Not added (no test-only code in the bundle): the e2e instruments `AudioContext.prototype.createGain` from an init script and reads master and element gains. Gain-per-element and master muting are also asserted in `engine.test.ts`. |
| §4.6 V10 | `engine.test.ts`: the real engine with a fake AudioContext, fake media elements and manual animation frames; pure tables in `planning.test.ts`. |
| §4.6 `make_numbered_clip(..., size=(640, 360))` and the e2e fixtures | As specified, plus `preview-music.m4a` and `preview-blue.mp4` for V8 and V2. |

## 5. Acceptance criteria and tests (decided: D3)

| # | Check | How |
|---|---|---|
| V1 | **Paused frames are exact** | Playwright, frame-numbered clip (constant 30 fps, 29.97 fps and a variable-rate source, all through A4.0 proxies): decode the proxy with FFmpeg to map normalized indices to burned-in frame numbers, then seek to a table of times including 0, mid-clip, both sides of a cut and the very last frame; read the canvas; the displayed number must equal the oracle number at the source frame `sceneAt` gives for that time. No tolerance. |
| V2 | **Layers match the export** | The A2 parity cases (two video tracks with the upper clip pillarboxed; text with background) created through the API; compare preview canvas colours to the same frames of the compositor export, A2 tolerance (16 per channel, DECISIONS 022). |
| V3 | **Scrubbing (plan 05)** | Drag the playhead: the decoded frame index changes during the drag and equals the expected frame on release; plan 05's frame snapping and "scrub pauses playback" still hold. |
| V4 | **Playback quality** | Play 2 s of the 60 fps frame-numbered clip with two 1080p-project layers: at least 90 % of expected frame indices appear, and the median drift between the shown frame and the clock is at most 1 frame. |
| V5 | **Paused latency** | Paused frame shown within 150 ms of a seek (median over the V1 table). |
| V6 | **Audio smoke** | One gain node per pooled element with the active clip's gain from `audioPlan`; the audio context runs during playback and is silent while scrubbing. No level measurement in the browser. |
| V7 | **No regression** | Frontend `check`/`build`, e2e (`editor.spec.ts`) and the existing scrub test pass. |
| V8 | **Unavailable proxy isolation** | With ready video at 0–5 s and a pending audio proxy on an audio track at 10–15 s, starting playback at 0 renders the ready video and advances the playhead without a validation error. With the proxy still pending, playback reaches 15 s and the music contributes silence. Use intercepted asset responses to keep it pending in the first run. In a second run, release a ready response while the playhead is inside the music clip. Observe the playhead continuing and use a test-only diagnostic of slot position and gain to verify that the music joins at the current source offset. |
| V9 | **Latest paused frame wins** | Delay the first draw after staging has begun, request a newer paused frame, and release the first draw. Assert that the first draw never changes visible pixels or `data-frame` and that only the newer frame publishes. Repeat with a playback or resize transition. |
| V10 | **Cuts and clock holds** | Use a fake clock and two visually distinct clips with different audio gain assertions. With a 60 fps cut at 1,000 ms, probe the frames before, at, and after the cut, including 992 ms. Verify that scene, slot, and gain select the same clip. Force a readiness hold and resume, then simulate EOF just before a cut and verify that playback advances without restarting the exhausted element. |

Budget numbers (V4, V5) are starting points; record measured values in `plans/results/`.

## 6. Decisions

| # | Topic | Choice | Source |
|---|---|---|---|
| D1 | Frame-exact proxies | A4.0 proxy v2 | user, 2026-12-04 |
| D2 | Facts in the browser | `preview_facts` from A4.0 | user, 2026-12-04 |
| D3 | Acceptance | Frame-numbered clip, pixel checks V1–V10 | user, 2026-12-04 |
| D4 | A2 prerequisites | Done on the A2 branch (AGENTS.md for compositor/renderer, regenerated types) | user, 2026-12-04 |
| D5 | Where the demuxer/reader lives | Move `demux` + `Reader` from `renderer/page/` into `compositor/` (with `mp4box`); both hosts import it; their `FrameSource`s stay host-specific | user, 2026-12-04 |
| D6 | Whole files or ranges | Range requests in the shared reader (moov first, then sample byte ranges); A4 owns DECISIONS 020's "streaming before A5"; the renderer switches to it in A5 | user, 2026-12-04 |
| D7 | Package wiring and types | `frontend` depends on `"@editor/compositor": "*"`; one `npm run gen:api` writes both generated `schema.d.ts` files, and a test fails if they differ | user, 2026-12-04 |
| D8 | Master clock and stalls | `AudioContext.currentTime` drives playback; if any active layer can't play (`readyState < HAVE_FUTURE_DATA`) for more than 100 ms, the clock holds ("buffering") until all can | user, 2026-12-04 |
| D9 | ms ↔ frame | The playhead stays in ms; `n` = the compositor's own ms→frame rounding (same as the export); source frames from `layer.sourceFrame` (segment-relative, DECISIONS 018) | user, 2026-12-04 |
| D10 | Drift and the frame shown | Track the shown frame with `requestVideoFrameCallback`; re-seek a video more than 100 ms off; hold the last good frame while an element seeks. The foundations' "≤ 1 frame" becomes the V4 median target | user, 2026-12-04 |
| D11 | Pool policy | At most 6 media elements (active + preload); preload the next clip on each track within 2 s; reuse an element across adjacent clips of the same asset whose source is continuous (e.g. both halves of a split); beyond the cap a layer shows a "too many layers to play live" placeholder; hidden elements stay in the DOM at 1×1 px with opacity 0 (spike: confirm Chrome keeps decoding them) | user, 2026-12-04 |
| D12 | Proxy not ready / no WebCodecs | Filter unavailable clips in the preview host, preserve original timeline positions and duration, and show availability status beside the canvas. Use playable proxies only. No `VideoDecoder`: paused frames come from a `<video>` seek with `requestVideoFrameCallback` (approximate, marked). Supported: current Chrome/Edge; Safari and Firefox best effort; e2e on Chromium | user, 2026-12-04 |
| D13 | Paused at the very end | Keep today's behaviour: the last frame is shown (the frame index is clamped to `durationFrames − 1` when paused at the end) | user, 2026-12-04 |
| D14 | Audio graph | `MediaElementAudioSourceNode` on the pooled elements (`<audio>` for audio-only `.m4a` proxies) → one `GainNode` per element (set from the active clip's `audioPlan` entry) → master; silent while scrubbing; the context is created and resumed on the first Play | user, 2026-12-04 |
| D15 | Canvas resolution | Backing store = stage size × `devicePixelRatio`, capped at the project size; `draw` in project units with a scale transform; repaint on document, playhead, resize, font load and media-status changes | user, 2026-12-04 |
| D16 | Font parity | Ship `DejaVuSans.ttf` inside `compositor/` and load it with `FontFace` in both hosts (the renderer stops using the system copy), so preview and export use the identical font file; draw text only after the font has loaded | user, 2026-12-04 |
| D17 | Old preview code | Delete `usePlaybackEngine.ts`, `scheduler.ts` and its test; keep `source.ts` only for proxy URLs. New pure, tested units: ms→frame for the preview, the pool plan for a time window, the drift decision | user, 2026-12-04 |
