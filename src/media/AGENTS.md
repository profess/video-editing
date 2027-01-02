# src/media/

## Purpose
Reads media files with FFmpeg's libraries, inside the app.

## Contents
- `media_file.hpp/.cpp`: `probe` (duration, size, rate, streams) and `run_filters` (decode audio or video, all or a `ReadRange` of it, and pass it through FFmpeg filters).
- `libav.hpp/.cpp`: opening files and other shared pieces around FFmpeg, also used by `src/engine/`.
- `pixel_buffer.hpp/.cpp`: FFmpeg's pictures as `CVPixelBuffer`, for the GPU and the Mac's encoders.
- `made_file.hpp`: a file made from an original, as the engine and the export get it (plan 29). `person` is the outline of the persons in the picture that is shown.
- `sound_reader.hpp/.cpp`: a file's sound from any time on, in the format of the mixer.
- `still.hpp/.mm`: reads pictures with ImageIO (D-053): upright, in sRGB, with their transparency, at most 4096 pixels long, and how much of them is transparent. `probe` uses it.
- `frames.hpp/.cpp`: one frame as a JPEG 384 pixels wide, and `AssetFrames`, the agent's `FrameSource`.

## How it fits in
Used by `src/analysis/`, `src/cli/`, the importer in `src/app/`, and (sound) the mixer. Playback has its own picture decoder in `src/engine/`; this one decodes in software and passes frames through filters.

## Gotchas
- A file is a still if its type is in the list of `open_still`. GIF isn't, so animated ones stay videos.
- The bytes of a still are multiplied by their opacity, as the drawer needs them.
- FFmpeg must stay LGPL: no `gpl` or `nonfree` feature in `vcpkg.json` (D2). `avutil_license()` says what was built.
- Times count from the start of the **file**, so sound and picture share one clock. The `ffmpeg` tool counts from the start of the stream, so for `.ts` files shot times differ from the web app's by about 20 ms (D-007).
- `FrameSink` gets each time in µs, by the time base at the **end** of the filters. Don't work it out from `pts`: `bwdif` changes the time base.
- Pictures come upright; sizes are those after rotation.
- Some files claim to be longer than their picture. A time after the last picture has no frame and throws `FrameUnavailable`, as in the web app.
- Messages of `MediaError` are for the user and never hold a path.
