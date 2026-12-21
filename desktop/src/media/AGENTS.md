# src/media/

## Purpose
Reads media files with FFmpeg's libraries, inside the app.

## Contents
- `media_file.hpp/.cpp`: `probe` (duration, size, rate, streams) and `run_filters` (decode audio or video and pass it through FFmpeg filters).
- `frames.hpp/.cpp`: one frame as a JPEG 384 pixels wide, and `AssetFrames`, the agent's `FrameSource`.

## How it fits in
Used by `src/analysis/` and `src/cli/`. This is not the playback engine (plan 12, D5): it decodes in software and one file at a time.

## Gotchas
- FFmpeg must stay LGPL: no `gpl` or `nonfree` feature in `vcpkg.json` (D2). `avutil_license()` says what was built.
- Times count from the start of the **file**, so sound and picture share one clock. The `ffmpeg` tool counts from the start of the stream, so for `.ts` files shot times differ from the web app's by about 20 ms (D-007).
- Pictures come upright; sizes are those after rotation.
- Some files claim to be longer than their picture. A time after the last picture has no frame and throws `FrameUnavailable`, as in the web app.
- Messages of `MediaError` are for the user and never hold a path.
