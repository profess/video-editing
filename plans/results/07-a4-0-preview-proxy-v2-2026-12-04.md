# 07-A4.0 results: proxy v2 (2026-12-04)

Spec: [07-a4-0-preview-proxy-v2.md](../completed/07-a4-0-preview-proxy-v2.md). Measured in the backend image (`final-project-arthakar-mseelige-backend:latest`, Debian FFmpeg 5.1) on the developer's Mac (Docker Desktop), one file at a time. v1 = the previous recipe (v2 without `fps=…:start_time=0`, `-fps_mode cfr`, `-bf 0`), run by a one-off command (not committed). Wall time includes reading the original; sizes are the proxy MP4.

## Proxy build time and size, v1 vs v2

Real uploads were read **read-only** from the main checkout's `data/media/` (duplicates of identical files skipped).

| File | Source | Rate (probed) | Duration | v1 time | v2 time | v1 size | v2 size | v1 frames | v2 frames | has_b_frames v1 / v2 |
|---|---|---|---|---|---|---|---|---|---|---|
| real 8def9a0b | 1280×720 | 30/1 | 4.0 s | 0.32 s | 0.24 s | 0.007 MB | 0.006 MB | 120 | 120 | 2 / 0 |
| real ccc8f7e6 | 720×1280 | 30/1 | 4.0 s | 0.35 s | 0.31 s | 0.075 MB | 0.074 MB | 120 | 120 | 2 / 0 |
| real 97d231f0 | 1280×720 | 30/1 | 6.0 s | 0.41 s | 0.38 s | 0.112 MB | 0.110 MB | 180 | 180 | 2 / 0 |
| real 47085d46 | 1280×720 | 30/1 | 28.9 s | 1.66 s | 1.70 s | 0.41 MB | 0.41 MB | 866 | 866 | 2 / 0 |
| real 90c49ebc | 1280×720 | 30/1 | 30.0 s | 1.48 s | 1.22 s | 1.30 MB | 1.45 MB | 900 | 900 | 2 / 0 |
| real ba78210f | 1280×720 | 30/1 | 15.0 s | 1.12 s | 0.89 s | 1.44 MB | 1.53 MB | 450 | 450 | 2 / 0 |
| real 26b2d9d6 | 1280×720 | 30/1 | 20.0 s | 1.43 s | 1.29 s | 1.94 MB | 2.08 MB | 600 | 600 | 2 / 0 |
| **real b5f4d872 (screen recording, .mov)** | 3456×2234 | 706680/14693 (≈ 48.1, variable) | 122.4 s | 54.0 s | 49.4 s | 21.3 MB | 11.1 MB | 14692 | 5889 | 2 / 0 |
| generated 1080p 29.97 (testsrc2 + tone, CRF 18) | 1920×1080 | 30000/1001 | 30.0 s | 3.06 s | 2.83 s | 3.87 MB | 4.03 MB | 900 | 900 | 2 / 0 |
| generated 4K60 (testsrc2 + noise, 1.75 GB) | 3840×2160 | 60/1 | 20.0 s | 38.3 s | 39.2 s | 1.46 MB | 1.46 MB | 1200 | 1200 | 2 / 0 |

Findings:
- **Build time is unchanged** (within noise; the extra `fps` filter costs nothing measurable). Short HD files build at 10-25× real time; the screen recording at about 2.5× real time; the 4K60 noise clip at about 0.5× real time (decoding a 700 Mbit/s source dominates).
- **Size:** +0-10 % on constant-rate sources (no B-frames), as expected (DECISIONS 023).
- **The screen recording is variable-rate.** v1 wrote 14692 frames (FFmpeg duplicated frames up to the stream's nominal rate); v2 writes 5889 frames at the probed average rate, the same rule as its intermediate, and is **half the size**. Its intermediate has the same rate and should have the same 5889 frames; this was not checked here (no intermediate of it exists in the main checkout's `data/`), but the media test checks the equality on a generated variable-rate source.
- Every v2 proxy has `has_b_frames == 0`; every v1 proxy had 2.

## Alignment (P1) and facts (P2)

Checked by `tests/media/test_media_layers.py` on generated sources: 30, 29.97, variable-rate and 240 fps (60 fps layers): equal `(fps_num, fps_den)`, equal frame count, first video packet at pts 0 in both layers, no B-frames in the proxy. `preview_facts` equals the renderer payload's facts for a video and an audio-only asset. All pass.

## To do (needs the dev database)

- **Backfill rebuild time for the dev database (P3):** restart the stack on the dev database after merging; every ready v1 proxy should be re-queued and rebuilt to v2 with `preview_facts`, and no intermediate should be rebuilt. Not run from the implementation worktree (the dev data and database belong to the main checkout and were not touched). Expected cost from the table above: about one minute for the current library, dominated by the screen recording.
- Frame-count equality of the screen recording's v2 proxy against its intermediate, once the intermediate exists.
