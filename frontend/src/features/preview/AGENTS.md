# src/features/preview/

## Purpose
Live preview of the timeline from each asset's **proxy** once ready (plan 07-a3), else its original file.

## Contents
- `scheduler.ts` (pure, tested): `slotAt` (clip + source time, or gap), `frameSlotAt` (paused: last frame at the very end), `nextClip`, `activeTexts`, `textBoxStyle` (mirrors the renderer: top 8 %, centre, bottom edge 92 %, font scaled by stage/project height).
- `source.ts` (pure, tested): `previewSrc(asset, id)`: proxy URL when `media.proxy === 'ready'`, else the original.
- `usePlaybackEngine.ts(doc, videos, srcFor)`: two `<video>` elements, double-buffered (active plays, standby preloads the next clip and swaps at the boundary). The clock follows the video's `currentTime` inside clips and wall time in gaps; user seeks during playback are picked up each frame; elements cache by URL (a newly ready proxy is picked up at the next load of that asset's clip, never mid-clip); decode errors mark the **URL** unplayable, so a proxy gets a fresh try.
- `Preview.tsx`: fixed-aspect stage, text overlay (DejaVu Sans web font, same as the export), transport.

## Gotchas
- When a clip runs to the end of its file the video becomes `ended` a few ms before the clock reaches the boundary. Never call `play()` then (it restarts from 0 and the next seek to the last frame can hang); treat it as finished. Found with a real browser; jsdom cannot test this.
- Re-seek tolerance is 20 ms while scrubbing and 250 ms while playing (avoids stutter).
