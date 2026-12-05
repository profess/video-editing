# app/media/

## Purpose
Facts about uploaded media and copies derived from it: probing, single frames, the footage index analyzers, and the proxy/intermediate transcodes.

## Contents
- `formats.py`: examples advertised by the upload-rules endpoint.
- `probe.py`: pure `parse_probe()` (a video or an audio stream required; audio-only files get `width = height = fps = 0`, `has_video = False` (plans/07-a2 §2.2); neither → `UnsupportedMedia`; rotation-aware display size, frame rate as a rational, duration floored to ms) and async `probe()`.
- `ffmpeg.py`: `run_capture()` (run FFmpeg, return stdout/stderr, `FfmpegError` with a short stderr tail).
- `frames.py`: `frame_args` / `grab_frame` (fast seek, one JPEG scaled to 384 px wide); `FrameSource` protocol and `FfmpegFrameSource` (reads originals through storage, LRU cache of 256 frames per instance); `FrameUnavailable`.
- `transcode.py` (plan 07-a3; proxy v2 plans/07-a4-0): pure builders `proxy_size`, `intermediate_size` (display size rounded down to even), `gop`, `intermediate_rate` (> 120 fps → 60), `proxy_args`, `intermediate_video_args`, `intermediate_audio_args`, key helpers, `VERSIONS`; `MediaAsset` (facts from the `assets` row, no re-probe); `build_layer()` (free-space guard → `NotEnoughSpace`, writes through storage, probes the output, counts the proxy's and the intermediate's frames; nothing stored on failure).
- `analysis/`: one analyzer per index layer (silences, transcript, shots, captions). See its AGENTS.md.

## How it fits in
`services/assets.py` probes on upload; the export job probes its output. The analyze job runs `analysis/`; the media job runs `transcode.py`; the agent job gives the agent an `FfmpegFrameSource` for `view_frames` when `LLM_AGENT_VISION=true`. Thumbnails and waveforms will also live here.

## Gotchas
- Cover-art streams (`attached_pic`) do not count as video.
- Rotation comes from the `rotate` tag or display-matrix side data; 90/270 swap width and height.
- Seeking to the very end of a file often decodes no frame; callers step back (see `agent/perception.py`).
- **Audio-only assets:** the proxy is `proxy.m4a` (AAC 128k stereo 48 kHz) and the intermediate is the WAV only (`video_key = None`); `proxy_size`/`gop` are never called for them.
- **Proxy (v2, `PROXY_VERSION = 2`):** shorter side ≤ 540 px (never upscaled), **the intermediate's alignment** (same `fps=…:start_time=0` rate, `-fps_mode cfr`, `-bf 0`), H.264 Main, 0.5 s GOP, AAC; `ProxyData` records its rate and frame count, which equal the intermediate's (media test P1). v1 proxies kept the source's own frame timing and B-frames. **Intermediate:** source resolution, CFR at `intermediate_rate`, H.264 High CRF 12, no B-frames, 1 s GOP, video only, plus a 16-bit 48 kHz stereo WAV.
- Mono sources become stereo at −3 dB per channel (FFmpeg's upmix), in the WAV intermediate and in the FFmpeg export alike.
- Colour tags pass through the intermediate encode unchanged. Untagged sources are ambiguous (FFmpeg reads BT.601, Chromium BT.709; DECISIONS 021).
- **Alignment contract (A2 and the A4 preview rely on it):** intermediate frame `i` (and, since proxy v2, proxy frame `i`) is source time `i / rate` from the container start (`fps=…:start_time=0` repeats the first frame back to 0); WAV sample 0 and, since proxy v2, proxy audio sample 0 are source time 0 (`ALIGN_AUDIO` = `aresample=async=1:first_pts=0` pads late audio).
- `run_capture` kills FFmpeg when its task is cancelled (shutdown cancels background media jobs).
- Debian's FFmpeg 5.1 in the image has `scdet`, `silencedetect`, `tile`, and `xstack` (checked 2026-11-12).
