# Derived media measurements (2026-12-01)

Plan: [07-a3-media-layers.md](../completed/07-a3-media-layers.md) §4.6. Script: `backend/scripts/measure_media.py`, in the backend container (Docker Desktop on Apple silicon, linux/arm64, Debian FFmpeg 5.1). Times are wall-clock for one FFmpeg run; × real time = source duration / encode time; memory = FFmpeg `maxrss`.

| Source | Facts | Step | Encode time | × real time | Output size | Peak memory |
|---|---|---|---|---|---|---|
| upload 5defd4f2 | h264 1280×720 23.98 fps, 63.0 s, 38.6 MB | proxy | 11.8 s | 5.34× | 17.5 MB | 209 MB |
| upload 5defd4f2 | h264 1280×720 23.98 fps, 63.0 s, 38.6 MB | intermediate video | 65.0 s | 0.97× | 118.7 MB | 314 MB |
| generated 4K60 noise (60 s) | h264 3840×2160 60.00 fps, 60.0 s, 501.8 MB | proxy | 74.7 s | 0.80× | 5.0 MB | 450 MB |
| generated 4K60 noise (60 s) | h264 3840×2160 60.00 fps, 60.0 s, 501.8 MB | intermediate video | 1119.9 s | 0.05× | 1524.7 MB | 2259 MB |

## Findings

- **Real footage (720p, 24 fps):** the proxy builds at 5× real time; the intermediate at about real time (≈ 15 Mbit/s, 3× the original's size). Fine for typical uploads.
- **Worst case (4K60 with per-frame noise, which defeats compression):** the intermediate took **18.7 min for 60 s** (0.05× real time), **1.5 GB per minute**, and FFmpeg peaked at **2.3 GB** of memory. Real 4K camera footage compresses far better than noise, but this bounds the cost. Some of this run overlapped other CPU-heavy work (test runs, image builds), so times are pessimistic.
- **Implications:** (1) the 5 GiB free-space guard is the right order of magnitude; (2) for long 4K uploads, `-preset medium` at CRF 12 is the bottleneck. A faster preset (quality is held by CRF; size grows somewhat) is the obvious lever if 4K uploads become common; recorded as a follow-up, not changed in A3; (3) the export-side re-measure (render speed and memory) is in A2's results.
