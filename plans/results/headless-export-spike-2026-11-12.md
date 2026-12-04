# Headless export spike: results (2026-11-12)

Spec: [07-0-headless-export-spike.md](../completed/07-0-headless-export-spike.md). Plan: [07-foundations.md](../07-foundations.md). Code (throwaway): `spikes/headless-export/`.

**Verdict: PASS.** A TypeScript Canvas 2D compositor in headless Chromium, in Docker on linux/arm64, produced frame-exact, A/V-synced, correctly mixed 1080p30 exports from browser-decodable intermediates. Five combinations passed every gating check. The fallback (G12) is not needed.

## Environment

| Item | Value |
|---|---|
| Machine | Docker Desktop on Apple silicon; container `uname -m` = **aarch64** |
| Image | `mcr.microsoft.com/playwright:v1.65.0-noble` + Ubuntu noble's `ffmpeg`, `python3`, `fonts-dejavu-core`. **1.0 GB** (the current backend image is 538 MB) |
| Browser | Playwright's bundled Chromium, `HeadlessChrome/158.0.8127.18`. (The user-agent string says `x86_64`; Chrome hardcodes that string.) Debian's `chromium` was not needed and was not tried |
| Test document | 60 s, 1920×1080, 30 fps: A (source 5-35 s) then B (source 0-30 s) on the main track; C (source 10-30 s) at 15-35 s, scaled 0.4, opacity 0.8; text; audio A + B at 1.0, C at 0.5 |
| Fixtures | 16-cell frame-index barcode, a flash frame + 10 ms click every 2 s (A, B), 1 kHz tone at −12 dBFS (A, B), 1.5 kHz (C) |

## Checker calibration (§9 step 1)

| Input | Result |
|---|---|
| FFmpeg reference render of the same document | **PASS**: 0 frame mismatches, sync 0.04 ms, levels −15.01 / −14.04 / −15.02 dB vs expected −15.02 / −14.05 / −15.02 |
| Deliberately broken copy (1 frame dropped at frame 100, audio +50 ms, −1.9 dB) | **FAIL as intended**: C1 1699 mismatches from frame 100; C2 83.6 ms; C3 about −1.94 dB on every window |

## C4: decodability and encoders (headless Chromium, linux/arm64)

| Codec (intermediate) | `isConfigSupported` | Decoded | Time for 1200 frames |
|---|---|---|---|
| H.264 High `avc1.640028` | yes | 1200/1200, timestamps exact | 0.53 s |
| VP9 `vp09.00.40.08` | yes | 1200/1200 | 0.90 s |
| AV1 `av01.0.08M.08` | yes | 1200/1200 | 0.71 s |

The encoders also exist: H.264 High and Baseline, VP9, AV1. Audio decoders: AAC and Opus. Our audio path uses PCM WAV sidecars, which need no decoder.

## Matrix (C1-C6)

| Run (intermediate / encode path / audio) | C1 frames | C2 sync | C3 levels | C5 output | Speed (60 s doc) |
|---|---|---|---|---|---|
| H.264 / **E1** (in-page H.264, stream copied) / A1 | pass (0 mismatches) | pass (0.04 ms) | pass | **FAIL**: `yuvj420p` (full range) | 17.9 s = 3.35× real time |
| **H.264 / E1t (in-page H.264 + one FFmpeg pass) / A1** ← chosen | pass | pass (0.04 ms) | pass | pass: H.264 High `yuv420p` 1080p30, AAC 48 kHz stereo, faststart | 27.2 s = **2.21×** (video 13.7 s, audio 1.1 s, FFmpeg 11.0 s) |
| VP9 / E1t / A1 | pass | pass | pass | pass | 35.4 s = 1.69× |
| AV1 / E1t / A1 | pass | pass | pass | pass | 27.5 s = 2.18× |
| H.264 / E1t / **A2** (FFmpeg audio mix) | pass | pass | pass | pass | 28.8 s = 2.08× |
| H.264 / E1t / A1, repeated | pass | pass | pass | pass | 27.8 s = 2.16× |
| **C6** repeatability (the two H.264 / E1t / A1 renders) | identical barcode sequences and click positions: **pass** | | | | |
| H.264 / **E2** (raw frames → FFmpeg) / A1 | **not measured**: the prototype wrote raw RGBA to a file (about 15 GB for 60 s) and filled the disk. E2 must stream to FFmpeg's stdin. Not needed, because E1t passes. | | | | |

## Intermediate cost (40 s 1080p30 fixture clips)

| Codec and settings | Encode time | Size |
|---|---|---|
| H.264 `libx264 -crf 12 -g 30 -bf 0` | **4.0-4.1 s** (about 10× real time) | 1.27-1.31 MB |
| VP9 `libvpx-vp9 -crf 15 -b:v 0 -g 30 -cpu-used 4` | 15.7-17.1 s | 1.31-1.45 MB |
| AV1 `libsvtav1 -crf 20 -preset 8 -g 30` | 76-96 s | 0.78-0.81 MB |
| (Source fixtures, `libx264 -crf 10`) | — | 2.25-2.51 MB |

**Caveat:** the fixtures are flat synthetic graphics that compress and decode trivially. Speeds and sizes for real camera footage will be much worse. **Re-measure in phase A with real footage** before sizing storage or setting render timeouts.

## Chosen combination (user decision, 2026-11-12)

| Part | Choice |
|---|---|
| Browser | Playwright's bundled Chromium (same Playwright version as `frontend/`) |
| Intermediate | **H.264** High, `libx264 -crf 12 -g 30 -bf 0 -pix_fmt yuv420p`, MP4 + faststart, video only; audio as a **PCM WAV sidecar** (48 kHz stereo) |
| Frame reading | mp4box.js demux; WebCodecs `VideoDecoder` from the last keyframe at or before the target, decoding forward into a timestamp-matched buffer (zero errors in every run) |
| Frame encode | In-page WebCodecs **H.264 High at 40 Mbps, Annex B** → **one FFmpeg pass**: `scale=in_range=pc:out_range=tv,format=yuv420p`, `libx264 -crf 18 -profile:v high`, BT.709 tags (`-colorspace/-color_primaries/-color_trc bt709 -color_range tv`) |
| Audio | `OfflineAudioContext` mix in the page → 32-bit float WAV → FFmpeg AAC 192 kbps |
| Transport | The page `fetch()`es binary POSTs to a local Node HTTP server (no base64 over CDP) |

## Lessons for phase A (renderer service)

1. **Never buffer large intermediate output on disk.** The E2 attempt filled the host disk (and then Docker Desktop stopped responding). The renderer should stream into FFmpeg's stdin, cap temp usage, and check free space before a render.
2. **Raw Annex B carries its own timing.** The first E1 mux read the stream's VUI timing (`r_frame_rate` 1200000) and every frame came out doubled. Pass the frame rate on the input (`-r 30`), or better, mux encoded chunks with their timestamps.
3. **Canvas frames encode as full range.** Always convert to TV range and tag BT.709 in the final FFmpeg pass. A stream copy fails C5.
4. **The double encode costs about 11 s per 60 s** (40 Mbps in-page, then CRF 18). Possible later optimization: build limited-range I420 `VideoFrame`s in WebGL so the page's stream can be copied directly.
5. **Not measured:** peak memory (Docker Desktop stopped responding after the disk-full event), linux/amd64, E2. Measure memory in phase A's renderer tests.

## Reproduce

See `spikes/headless-export/README.md`: `make-fixtures.sh`, `render-reference.sh`, `check.py`, `probe.mjs`, `driver.mjs --codec h264 --encode e1t --audio a1`, `run-matrix.sh`.
