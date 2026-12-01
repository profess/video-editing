# app/media/

## Purpose
Facts about uploaded media: probing, single frames, and the footage index analyzers.

## Contents
- `probe.py`: pure `parse_probe()` (video stream required, rotation-aware display size, frame rate as a rational, duration floored to ms) and async `probe()`.
- `ffmpeg.py`: `run_capture()` (run FFmpeg, return stdout/stderr, `FfmpegError` with a short stderr tail).
- `frames.py`: `frame_args` / `grab_frame` (fast seek, one JPEG scaled to 384 px wide); `FrameSource` protocol and `FfmpegFrameSource` (reads originals through storage, LRU cache of 256 frames per instance); `FrameUnavailable`.
- `analysis/`: one analyzer per index layer (silences, transcript, shots, captions). See its AGENTS.md.

## How it fits in
`services/assets.py` probes on upload; the export job probes its output. The analyze job runs `analysis/`; the agent job gives the agent an `FfmpegFrameSource` for `view_frames` when `LLM_AGENT_VISION=true`. Proxies, thumbnails, and waveforms will also live here.

## Gotchas
- Cover-art streams (`attached_pic`) do not count as video.
- Rotation comes from the `rotate` tag or display-matrix side data; 90/270 swap width and height.
- Seeking to the very end of a file often decodes no frame; callers step back (see `agent/perception.py`).
- Debian's FFmpeg 5.1 in the image has `scdet`, `silencedetect`, `tile`, and `xstack` (checked 2026-11-12).
