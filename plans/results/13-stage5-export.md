# Export quality: VideoToolbox against x264

Plan 13, stage 5: which quality setting of `h264_videotoolbox` matches the web app's x264 at CRF 18 (preset as in `renderer/src/ffmpeg.ts`). Measured 2026-12-22 on an Apple Silicon Mac with FFmpeg's command-line tool, on three demo clips. SSIM is against the source.

| Clip | x264 CRF 18 | VideoToolbox, quality 70 |
|---|---|---|
| `agent.mp4` | 3.40 Mbit/s, SSIM .99311 | 4.39 Mbit/s, SSIM .99263 |
| `first.mp4` | 4.06 Mbit/s, SSIM .98657 | 4.25 Mbit/s, SSIM .98644 |
| `blue_green.mp4` | same | same |

**Result: quality 70** (`kQuality` in `src/export/export_video.cpp`). It looks the same as the web app's export and is 5 to 29 % larger.

Checked by `tests/export_test.cpp`: exported frames match the preview, the sound sits where it belongs, cancelling leaves no file, and a file that can't be read is named.

Not measured: footage from a phone or camera. The clips are short and simple, so the sizes may differ more there.
