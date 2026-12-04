# A2 compositor renderer results (2026-12-04)

Spec: [07-a2-compositor-renderer.md](../completed/07-a2-compositor-renderer.md) §4.4-§4.7. Environment: Docker Desktop on Apple silicon (linux/arm64, kernel 6.10, 6 CPUs and 5.9 GB for the VM), renderer image `mcr.microsoft.com/playwright:v1.65.0-noble` with Ubuntu's FFmpeg 6.1, backend image with Debian's FFmpeg 5.1.

## Acceptance

| # | Criterion | Result |
|---|---|---|
| R1 | Parity check (five cases) | **Pass**, 5/5 (details below), after two test-fixture fixes and one tolerance change (DECISIONS 021, 022, both confirmed by the user 2026-12-04) |
| R2 | Existing backend and frontend tests pass | **Pass**: backend `make lint typecheck test` → 439 passed, 0 skipped (parity included, renderer running); frontend `npm run check` (159 tests) and `build`; `@editor/compositor` check (39 tests); `@editor/renderer` check (22 tests). The agent eval needs a real LLM and was not re-run; no agent prompt or tool changed |
| R3 | `EXPORT_RENDERER=compositor` export of a real project end to end | **Pass**, driven through the HTTP API (details below): a real three-clip project with text exported by the compositor renderer, 20 s 1920×1080 60 fps, matching the sources |
| R4 | Render speed and peak memory recorded | **Done** (table below); the 60 s 4K60 noise clip was replaced by a 20 s 4K60 test pattern (host disk) |
| R5 | Contract tests both ways | **Pass**: `compositor/test/contract.test.ts` and `backend/tests/unit/test_capabilities.py`; regenerating `schema.d.ts` and `capabilities.json` from the running backend gives no diff |

## R1: parity (`backend/tests/render_service/test_parity.py`)

Run: `docker compose up -d renderer && docker compose run --rm backend pytest -m renderer` → **5 passed in 48 s**.

| Case | Checks | Measured |
|---|---|---|
| 1. Edit sequence of `test_edit_and_export_end_to_end` | 6000 ms, 1920×1080, 60 fps; green 2000 ms, red 3500 ms, blue centre and black pillarbox 5000 ms; "Intro" brightens the centre | All pass. Frames 360 = 360 (FFmpeg). Worst colour difference vs FFmpeg: **13** (saturated blue, (0, 1, 239) vs (0, 0, 252)); every other crop ≤ 2 |
| 2. Text past the end at 120 fps | 1500 ms, 1280×720, 120 fps; black corner at 1400 ms | All pass. Frames 180 = 180. Worst difference **2** (red (249, 1, 1) vs (251, 0, 0)) |
| 3. Two video tracks | 500 ms blue centre; 2000 ms green centre, blue in the upper clip's pillarbox | (0, 1, 239), (0, 127, 4), (0, 1, 239): the track below shows through the transparent bars (DECISIONS 015) |
| 4. Audio track | mean volume 0-900 ms < −60 dB; 1100-2900 ms in −18..−13 dB | **−91.0 dB** and **−15.1 dB** |
| 5. Text with background | text region brighter than (16, 16, 16); corner black | (26, 26, 26); (0, 0, 0). Frames 180 = 180; worst difference vs FFmpeg **1** |

What the first runs found (fixed before the passing run):

1. **Ambiguous test clips (DECISIONS 021).** The lavfi clips were HD, untagged, with BT.601 numbers. FFmpeg reads untagged video as BT.601; Chromium reads it as BT.709, so every colour differed by 19-24 levels (red (254, 24, 0) vs (254, 0, 0)). Checking the YUV numbers showed both renderers were consistent: the compositor's output is correct BT.709 for Chromium's reading and tagged so, and FFmpeg passes the source numbers through untagged. Fix: `make_clip` now encodes BT.709 and tags it (like real footage), and `sample_rgb` applies the tag (FFmpeg 5.1's RGB conversion ignores it).
2. **Chromium's BT.709 blue (DECISIONS 022).** With tagged clips, only saturated blue differed (13 levels). Isolated in the renderer image: Chromium turns BT.709 blue (Y 31, Cb 239, Cr 117) into RGB (0, 0, 239) through every API (canvas `drawImage`, `createImageBitmap`, `VideoFrame.copyTo({format: "RGBA"})`), with and without `--disable-gpu` / `--force-color-profile=srgb`. Its own WebCodecs encode/decode round trip is exact. This matches libyuv's BT.709 blue coefficient clamped to 2.0 (true 2.112), at most 12.5 levels for pure blue. Not a renderer bug; the parity tolerance is 16 (spec §4.4 updated).
3. **Mono upmix.** The first audio run read −18.1 dB: a mono tone is upmixed to stereo at −3 dB per channel, both in the WAV intermediate and in the FFmpeg compiler (`aformat=channel_layouts=stereo`), so both exporters agree. The test tone is now stereo, which checks the mixer at full level (−15.1 dB = the source's RMS).

Also checked: WebCodecs' H.264 carries TV-range numbers although its VUI says full range, and `muxArgs`' `scale=in_range=pc:out_range=tv` leaves them unchanged in FFmpeg 6.1, so the final file is correct TV-range BT.709 (blue (32, 240, 118)). Recorded as a renderer gotcha.

## Renderer bugs fixed

1. **Peak memory.** `stats.peak_memory_bytes` read cgroup v2 `memory.peak`, which covers the container's whole life and can't be reset on kernel 6.10: after the parity runs it already said 2.05 GB before any measurement. The render now samples `memory.current` every 250 ms and reports the highest value (`renderer/src/memory.ts`, tested). Spec §2.5 updated.
2. **One failed render took the whole service down.** During the first measurement run, a 3840×2160 output render pushed the container out of memory; the kernel killed FFmpeg, the next write to its stdin raised `EPIPE` as an unhandled `'error'` event, and the Node process exited (every later render then failed with a connection error). The child and its stdin now have error listeners and writes go through `writeChunk` (`renderer/src/pipe.ts`, tested with real child processes), so the render fails with `ffmpeg_failed` and the service stays up. In the rerun, both 2160p renders failed (`page_error`: Chromium's tab crashed) and the next renders succeeded on the same service. Spec §2.5 updated.

## R4: render speed and memory

Sources: the real uploads from the main checkout's `data/media` (a 3456×2234 ≈ 48 fps screen recording of 122 s, and three short phone/demo clips), uploaded through the API, plus a generated 20 s 4K60 test pattern. A3's 60 s 4K60 noise clip (0.5 GB original, 1.5 GB intermediate, 19 min to build) was **not** used: the host had under 5 GiB free disk, and the backend's media free-space guard was lowered to 1 GiB for this local run only.

Run: `docker compose run --rm backend python -m scripts.measure_render --no-4k` (the 4K60 pattern was already uploaded by an earlier run of the script, which generated it). The `original.mp4` rows are three different short demo clips (the script names rows by file name).

- **1080p60 output is near real time from 720p sources (1.05-1.24×) and about 0.6-0.7× from 4K-class intermediates** (20 s of 3840×2160 in 32 s; 60 s of the 3456×2234 screen recording in 86 s). Decoding the large intermediate dominates.
- **Peak memory 2.0-2.5 GB** for every 1080p render (container `memory.current`, which includes page cache and `/dev/shm`, so it overstates what the process needs).
- **Output at source size (2160 lines) fails on this machine**: Chromium's tab crashed after 6-12 s at ≈ 2.7 GB, both for the 4K pattern and the screen recording. The Docker VM has 5.9 GB shared with MySQL, the backend and other projects' containers, with swap full. A 4K export needs a larger memory budget (or a smaller encoder buffer) before 4K output is offered; see open items. The × real time figure of failed rows is meaningless.


<!-- measure_render -->
Measured 2026-12-04 by `backend/scripts/measure_render.py`. Wall time = `POST /renders` to final status (Chromium start, media download, audio mix, frames, FFmpeg mux, upload); × real time = clip duration / wall time; peak memory = the renderer container's highest `memory.current` during the render (includes page cache and `/dev/shm`).

| Source | Facts | Output | Wall time | × real time | MP4 size | Peak memory | Outcome |
|---|---|---|---|---|---|---|---|
| original.mp4 | intermediate 1280×720 30.00 fps, clip 30.0 s | 1920×1080 60 fps | 24.1 s | 1.24× | 5.4 MB | 1998 MB | ok |
| generated-4k60-testsrc-20s.mp4 | intermediate 3840×2160 60.00 fps, clip 20.0 s | 1920×1080 60 fps | 32.3 s | 0.62× | 16.9 MB | 2534 MB | ok |
| generated-4k60-testsrc-20s.mp4 | intermediate 3840×2160 60.00 fps, clip 20.0 s | 3840×2160 60 fps | 5.7 s | 3.54× | 0.0 MB | 2699 MB | failed: {'code': 'page_error', 'message': 'page.evaluate: Target crashed '} |
| original.mp4 | intermediate 1280×720 30.00 fps, clip 20.0 s | 1920×1080 60 fps | 19.1 s | 1.05× | 7.8 MB | 2093 MB | ok |
| original.mp4 | intermediate 1280×720 30.00 fps, clip 15.0 s | 1920×1080 60 fps | 14.1 s | 1.07× | 6.1 MB | 2073 MB | ok |
| original.mov | intermediate 3456×2234 48.10 fps, clip 60.0 s | 1920×1080 60 fps | 85.5 s | 0.70× | 5.0 MB | 2463 MB | ok |
| original.mov | intermediate 3456×2234 48.10 fps, clip 60.0 s | 3456×2160 60 fps | 11.5 s | 5.19× | 0.0 MB | 2730 MB | failed: {'code': 'page_error', 'message': 'page.evaluate: Target crashed '} |
<!-- /measure_render -->

## R3: end-to-end export through the running stack

Stack: `docker compose up` (mysql, backend, renderer) with `EXPORT_RENDERER=compositor` on the backend; driven with `curl` against the API (no browser), on the real files in the main checkout's `data/media`.

1. Created a project; uploaded `screen.mp4` (1280×720 30 fps, 30 s, no audio) and `talk.mp4` (1280×720 30 fps, 28.9 s, AAC); both media jobs succeeded (the analyze jobs failed only at captions, because the local run has no LLM key: 403).
2. `add_clip` ×2, `trim_clip` (0-4 s; 2-8 s, ripple), `add_text` "R3 compositor export" at 0.5-3.5 s, then `POST /projects/{id}/exports` → job succeeded in 11 s, `result.renderer = "compositor"`, 10 000 ms, 1920×1080 60 fps, 2.7 MB, render 9.2 s, peak 2.04 GB.
3. Uploaded the real screen recording (`.mov`, 3456×2234 ≈ 48 fps, 131 MB; media job 197 s), added it, trimmed to 30-40 s, added "Real screen recording" text, exported → succeeded in 26 s (render 23.9 s, peak 2.42 GB), 20 000 ms, 3.6 MB.
4. Checked the download (`GET /jobs/{id}/output`) with ffprobe: H.264 High, 1920×1080, 60/1, **1200 frames**, BT.709 TV range, AAC stereo 48 kHz, 20.000 s. Frame at 2 s = `screen.mp4` at 2 s with the title over it; at 7 s = `talk.mp4` at 5 s; at 12 s = the recording at 32 s (pillarboxed) with the second title. Audio: 0-4 s silent (−91 dB, the source has no audio); the recording's 10 s slice has mean −43.7 dB in both the export and the source.

Not done: clicking Export in the browser UI. The API calls are the ones the UI makes; the UI's export flow is unchanged by A2.

## Frontend minimal step (spec §2.2)

Done in this change: regenerated `frontend/src/shared/api/schema.d.ts` (audio tracks, `has_video`, `/capabilities`); `has_video` in the test builders (plus `audioAsset()`); audio-only assets in the library with a music icon and "audio only"; dropping one on the video track shows "Audio-only files can’t go on the video track." (from the backend's `asset_has_no_video` rule). Three new tests (159 frontend tests in total).

## Not done / open

- **4K output** crashes Chromium on this 5.9 GB Docker VM (R4). Before 4K export is offered: measure on a larger memory limit, and consider a smaller encoder bitrate/queue or `shm_size`.
- A3's 60 s 4K60 noise clip was not re-measured (host disk); the 20 s 4K60 test pattern stands in.
- The agent eval was not re-run (needs a real LLM; nothing agent-facing changed).
- The upload picker still accepts `video/*` only, so audio-only files can be added only by drag and drop or the API (plan 08).
- Untagged SD sources: FFmpeg reads them as BT.601 and Chromium as BT.709, so the two exporters differ for them (DECISIONS 021). Real footage is normally tagged.
- The renderer fetches intermediates whole, not streamed (DECISIONS 020), until A5.
- These runs used a local compose override (other ports, a 1 GiB media free-space guard, no LLM key); none of it is committed.
