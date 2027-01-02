# Export options: quality, sizes and checks

[Plan 26](../26-export-options.md), 2027-01-02, on an Apple Silicon Mac (10 cores, 16 GB).

## Quality of H.264 and HEVC

Measured with Homebrew's FFmpeg (the same VideoToolbox encoders), 5 s from second 2 of four clips, a key frame every 120 frames. SSIM is against the decoded clip, rates are of the whole file.

| Clip | H.264 at 50 | 70 | 85 | HEVC at 50 | 70 | 85 |
|---|---|---|---|---|---|---|
| `demo/agent.mp4`, 1080p60 | 1.22 Mbit/s, .9868 | 3.96, .9921 | 9.62, .9934 | 0.92, .9848 | 3.51, .9917 | 8.04, .9931 |
| `demo/first.mp4`, 720p30 | 0.73, .9756 | 2.38, .9830 | 5.17, .9843 | 0.43, .9737 | 2.19, .9827 | 4.83, .9842 |
| `eval/broll.mp4` | 1.98, .9729 | 4.80, .9783 | 8.30, .9790 | 1.51, .9694 | 4.82, .9781 | 8.01, .9789 |
| a game recording, 1670 × 1080, 60 fps | 4.92, .9554 | 13.08, .9712 | 30.27, .9747 | 3.84, .9516 | 11.60, .9700 | 26.22, .9741 |

**Result: 50, 70 and 85 for both.** HEVC at 70 is at most .0012 below H.264 at 70, and 0 to 11 % smaller. 65 was the plan's guess: 21 to 40 % smaller, but up to .0046 worse, so not "as good". 75 is at most .0003 below, but larger than H.264 in all four. The gain of HEVC at the same quality is small with Apple's encoder; its point is sizes over 4096 pixels. "Small file" is 2.4 to 3.3 times smaller than "normal" with H.264, and "high" 1.7 to 2.4 times larger.

Not measured: footage from a camera.

## Every format from one project

5 s of the game recording in a 1920 × 1080 project at 60 fps with two captions; debug build (preset `app`), times with other work running.

| Export | Time | File |
|---|---|---|
| H.264, normal | 3.6 s | 4.7 MB |
| H.264, small, 720 | 6.9 s | 1.1 MB |
| HEVC, normal | 2.7 s | 4.0 MB |
| HEVC, 2160 | 10.0 s | 7.6 MB |
| ProRes 422 HQ | 3.7 s | 272 MB |
| GIF, 360 | 5.6 s | 8.6 MB |
| PNG | 0.8 s | 1.0 MB |
| WAV / M4A, 5 s of speech | 0.1 s / 0.2 s | 1.4 MB / 0.1 MB |

- **macOS reads them** (AVFoundation, which QuickTime uses): all movies are playable, with the tags `avc1`, `hvc1` and `apch`. Their pictures at 1 s look the same side by side. WAV and M4A were read with `afinfo`.
- **Captions in the file:** macOS finds a track `tx3g` that can be switched on, with both texts at 0.5-1.5 s and 2-3 s.
- **GIF:** macOS finds 75 pictures in 5 s.
- **Vertical:** the same project after `resize_project` to 1080 × 1920 fills the picture.
- **Fine lines:** a slowly turning 3840 × 2160 grid with lines of one pixel, exported at 480. Mean change of brightness from frame to frame: 5.7; the best possible (FFmpeg, `area`) has 5.1, skipping pixels 19.4, and bilinear without averaging 14.6. So drawing at twice the size is enough.

## A bug found in the preview

The ProRes test had wrong colours, not in the file but in our reading of it: the hardware decoder gives 4:2:2 pictures with 10 bits, and `FrameDrawer` took everything but 4:2:0 for 8 bits. So ProRes footage was shown and exported in wrong colours before. Fixed in `frame_drawer.mm`; `Codecs.AreReadByFfmpeg/ProRes` covers it.

## The agent

`gemma4-12b`, only the cases that the prompt could affect.

| Case | First | After a second change to the prompt |
|---|---|---|
| Make this a vertical video for TikTok | 4 of 5 (one timeout) | 2 of 2 |
| Crop this to 9:16 | 0 of 2: it chose 608 × 1080 | 2 of 2 |
| Remove the background | 2 of 2 | 2 of 2 |
| Blur the face of the person | 2 of 2 | not run again |

608 × 1080 has the right shape, but a third of the pixels. The prompt now says to keep the length of the shorter side. The runs in the first round that took 175 to 184 s waited for the server.

## Not checked

Nobody has watched the files in QuickTime, the GIF in a browser, or ProRes in another editor. The dialog and the size menu were seen in pictures of the window tests, which draw no preview. The screenshot of the export dialog in the repo's `README.md` is still the old one.
