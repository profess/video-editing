# 07-A4: Editor preview on the compositor

Status: **draft spec** (2026-12-04). Prerequisite: [07-a4-0](07-a4-0-preview-proxy-v2.md) (frame-exact proxies, `preview_facts`) is implemented. All decisions in §6 (D1-D17) are confirmed by the user (2026-12-04). A readiness goldfish test of A4's scope (2026-12-04) produced the decision list. **Next:** write §4 (detailed implementation) from §6, then a goldfish test of this spec.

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

To be written from §6 (all decided). Expected areas: `compositor/` (shared demux/reader, font asset, a tolerant scene variant or pre-filter for missing facts), `frontend/package.json` (`@editor/compositor` dependency), `features/preview/` (new engine; old engine and scheduler removed), `features/editor/model/` (facts map from assets), tests and e2e (§5), docs.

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
