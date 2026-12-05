# src/features/preview/

## Purpose
Render the project's live and paused preview using the same compositor as export.

## Contents
- `Preview.tsx`: fitted canvas, shared DejaVu font, transport, and availability status.
- `engine.ts`: AudioContext playback, playhead subscription, proxy lifecycle, and frame publication.
- `stagedDraw.ts`: one serialized draw, one pending request, and atomic canvas publication.
- `decoderFrames.ts`: ranged proxy WebCodecs readers, with a bounded approximate media seek fallback.
- `elementPool.ts`: reusable media elements (1×1 px, opacity 0; also the "Too many layers to play live" placeholder), their gain nodes, readiness for buffering, and drift re-seeks.
- `facts.ts`, `frames.ts`, `pool.ts`, `clock.ts`, `drift.ts`, `stall.ts`: pure availability, ms→frame, pool plan, audio-clock, drift (`driftAction`, 100 ms) and buffering (`stallDecision`, 100 ms below `HAVE_FUTURE_DATA`) rules.
- `source.ts`: proxy URLs.
- `planning.test.ts`: tables for clip boundaries at a cut, availability, pool plan (continuous runs, cap/overflow, preload order), clock, drift and stall.
- `stagedDraw.test.ts`: latest-frame-wins publication (V9).
- `engine.test.ts`: the engine with a fake AudioContext, fake media elements and manual animation frames: cut at 992 ms, a >100 ms stall holding and releasing the clock, early EOF before a cut, Pause muting (V10).
- `Preview.test.tsx`: one canvas, availability status beside it, no media elements while paused.

## How it fits in
Preview consumes editor document and media queries and writes transport position through the editor store. It is the frontend application feature that imports the compositor.

## Gotchas
- Use the displayed document (`useDisplayedDocument`: the open proposal's `document_after` in Proposed view, plan 09, else the saved one), unfiltered, for transport duration; filter unavailable clips only in the compositor input. Proposed view shows a "Proposed (not saved)" label.
- Scene, pool, and gain selection share snapped project frame boundaries.
- Explicit user seeks advance the seek revision. Internal playback ticks update the playhead without reanchoring the clock.
- Module layout differs from spec 07-a4 §4.4-4.5 (recorded there): `engine.ts` is the spec's `usePreviewEngine`, `elementPool.ts` also holds `elementFrames`/`audioGraph`/`placeholder`, and `decoderFrames.ts` also holds the `seekFrames` fallback.
- The playback start holds the clock (no "Buffering" label) until the first active elements can play; only a later stall over 100 ms shows "Buffering…".
- Proxy caches (ranged `Track`s, per-clip readers, element URLs) are invalidated by bumping a `?preview=N` epoch when an asset's `preview_facts` or proxy status changes identity. **Known limitation:** a rebuild that keeps identical facts and finishes between two asset polls is invisible (no backend revision token; TanStack Query keeps equal objects' identity), so cached sample tables may stay until the preview remounts.
- D11 spike outcome: 1×1 px, opacity 0 elements keep decoding in Chromium and `drawImage` gets current frames (V4 run: 99 % coverage).

Solo filters compositor inputs using displayed track IDs while retaining the original transport duration.
