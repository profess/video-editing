# src/export/

## Purpose
Writes the project, or a part of it, as a video, sound, GIF or picture (plan 13, stage 5; plan 26), and reads and writes caption files.

## Contents
- `export_video.hpp/.cpp`: `export_video`: goes through the frames, draws and mixes them, reports progress, and can be cancelled. `check_export` says beforehand why it isn't possible.
- `export_options.hpp/.cpp`: `ExportOptions`, and what follows from them: size, frames, length, file ending, and what is refused. Pure.
- `caption_file.hpp/.cpp`: SRT and WebVTT, both ways. Pure.
- `writer.hpp`: what the loop over frames writes to. `movie_writer`: H.264, HEVC or ProRes with sound and captions; `sound_writer`: M4A or WAV; `gif_writer`. A picture needs none.
- `encoded_file.hpp/.cpp`: what the writers share: a file with FFmpeg's muxer, and a sound stream.

## How it fits in
Uses the same playback rules (`src/playback/`), decoders, mixer and `FrameDrawer` as the preview, which is why both look the same. `ExportController` in `src/app/` runs it on a thread and offers the options; `caption_import` there uses `read_captions`.

## Gotchas
- It waits for stills as for videos, and fails with their name if one can't be read.
- The quality numbers are measured: H.264 in [plan 13](../../plans/results/13-stage5-export.md), the others in [plan 26](../../plans/results/26-export-options.md).
- It writes `<name>.part` and renames it at the end, so a cancelled export leaves nothing and an existing file survives. Caption files too, after the video.
- An output smaller than the project is drawn at twice its size and averaged. Without that the drawer skips pixels, and fine lines flicker.
- `h264_videotoolbox` refuses more than 4096 pixels on a side.
- QuickTime knows HEVC only with the tag `hvc1`.
- A caption track in an MP4 shows one text at a time, so `without_overlaps` cuts them first. Its `extradata` must hold a look, or players may show nothing.
- The cues are read before the caption track is hidden.
- The GIF encoder drops the length of the last picture without `AV_CODEC_FLAG_FRAME_DURATION`.
- Every clip that needs a file made from its original and is in the output (`uses_made`) must have it in `made`, or the export fails and names the clip; `use_original` makes exceptions. Smooth slow motion that this Mac can't make is always refused (plan 29 §4.4).
- The outline of a person is needed even with `use_original`, or the background would be seen. That clip then needs the outline of the original.
- macOS's AAC encoder takes only 16-bit samples.
- Each frame is drawn in an autorelease pool; without it Metal's memory grows until the end.
