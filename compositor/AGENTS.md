# compositor/

## Purpose
`@editor/compositor`: the shared, pure TypeScript rules that turn a project document into pictures and sound (plans/07-a2 §2.4). The renderer service uses it for exports now; the editor preview uses it, so preview and export can't drift apart (07 G7).

## Contents
- `src/schema.d.ts` (generated, `npm run gen:api -w frontend`, backend running) and `src/types.ts`: document types re-exported from the OpenAPI schema (`ProjectDocument`, track/clip/text types); `AssetFacts` / `Facts` (per asset: the **intermediate's** rate, frame count and size, `has_video`, `has_audio`); `CompositorError`.
- `src/round.ts`: `roundHalfUp(a, b)` (integer, never `Math.round`), `frameAt(ms, fps)`, `endMs(doc)`, `durationFrames(doc)`.
- `src/scene.ts`: `sceneAt(doc, n, facts) -> Layer[]` for output frame `n` (tracks walked once, bottom to top: video → one `VideoLayer` with `sourceFrame` and `rect`; overlay → `TextLayer`s; audio → nothing), the segment-relative source-frame rule (DECISIONS 018).
- `src/fit.ts`: `containRect(w, h, W, H)` (integer letterbox/pillarbox).
- `src/text.ts`: pure `textLayout(lines, style, W, H)` (matches FFmpeg `drawtext`: block centred, lines left-aligned, top 8 % / centre / bottom 92 %, 12 px background box; DECISIONS 019) and `drawText(ctx, …)`.
- `src/draw.ts`: `draw(layers, frames, ctx, W, H)` (clear to black, then layers in order) and the `FrameSource` interface.
- `src/audio.ts`: `audioPlan(doc, facts) -> {entries, totalSamples}` at `SAMPLE_RATE` 48 kHz (sounding clips: video-track clips with audio, every audio-track clip; frame-snapped sample ranges).
- `src/registry.ts`: what the compositor implements (`trackKinds`, `overlayItemKinds`, `properties`, `effects`, `transitions`). `src/capabilities.json` (generated, `npm run gen:capabilities`) is the backend's `GET /capabilities`.
- `src/index.ts`: public exports.
- `src/media/`: shared whole-file and ranged MP4 demux and WebCodecs decoder.
- `src/font.ts`, `assets/`: shared DejaVu font loader, font and licence.
- `cases/scene_at.json`, `cases/audio_plan.json`, `cases/fit_text.json`: canonical, fully explicit case tables (§2.4 rows). The desktop app's planner runs them too.
- `test/cases.test.ts` (both tables), `test/fit_text.test.ts` (`containRect` and `textLayout` tables), `test/contract.test.ts` (registry keys == `capabilities.json`, both ways).
- `scripts/gen-capabilities.mjs`: writes `src/capabilities.json` (sorted keys, 2-space indent) from `${API_URL:-http://localhost:8000}/capabilities`.

## How it fits in
An npm workspace (root `package.json`). Imported as source (`exports: ./src/index.ts`) by `renderer/` (Node for `durationFrames`, the bundled page for everything else); the frontend imports it from A4. `npm run check -w @editor/compositor` (typecheck + vitest) runs in CI. The Python side of the contract is `backend/tests/unit/test_capabilities.py` (committed JSON == endpoint).

## Gotchas
- Python is the source of the document types (G10): after a backend schema change, regenerate `src/schema.d.ts` and, if `/capabilities` changed, `src/capabilities.json`, then implement the new keys in `registry.ts` (the contract test fails until both sides agree).
- Every time computation is integer (`roundHalfUp`); the frame rounding matches `frontend/src/shared/lib/time.frameAt`. Update the paired case tables when changing it.
- `FrameSource` implementations keep **one decoder per clip**, never per asset.
- Facts are about the **intermediate**, not the original (its size and rate may differ, e.g. > 120 fps sources are 60 fps intermediates).

sceneAt skips hidden visuals and audioPlan skips muted audio. Both preserve document duration.
