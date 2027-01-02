# src/export/

## Purpose
Writes the project as an MP4 (plan 13, stage 5).

## Contents
- `export_video.hpp/.cpp`: `export_video`: goes through all frames, draws and mixes them, reports progress, and can be cancelled.
- `movie_writer.hpp/.cpp`: H.264 and AAC into an MP4, with macOS's encoders.

## How it fits in
Uses the same playback rules (`src/playback/`), decoders, mixer and `FrameDrawer` as the preview, which is why both look the same. `ExportController` in `src/app/` runs it on a thread.

## Gotchas
- It waits for stills as for videos, and fails with their name if one can't be read.
- `kQuality` 70 matches the web app's x264 at CRF 18; measured in [the results](../../plans/results/13-stage5-export.md).
- Every clip that needs a file made from its original must have it in `made`, or the export fails and names the clip; `use_original` makes exceptions. Smooth slow motion that this Mac can't make is always refused (plan 29 §4.4).
- It writes `<name>.part` and renames it at the end, so a cancelled export leaves nothing and an existing file survives.
- macOS's AAC encoder takes only 16-bit samples.
- Each frame is drawn in an autorelease pool; without it Metal's memory grows until the end.
