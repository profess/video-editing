# Playback test, 2026-12-22

Plan 13 §4.1. M1 Pro, mains power, Low Power Mode off, `app-release` build with uncommitted changes, generated 30 s clips. Times in ms. One run per clip.

| Clip | Dropped | Near picture, median / worst | Exact frame, median / worst | Seeks timed out (of 50) | Scrubbing, pictures/s | Picture after sound, median / worst |
|---|---|---|---|---|---|---|
| `phone` | 0.26 % | 24 / 258 | 240 / 554 | 1 | 52 | 0 / 6 |
| `hlg` | 0 % | 13 / 74 | 68 / 154 | 2 | 29 | -5 / -16 |
| `vfr` | 5.5 % | 30 / 195 | 96 / 220 | 2 | 25 | -17 / -25 |
| `rotated` | 0 % | 27 / 199 | 94 / 212 | 2 | 28 | -4 / -16 |
| `long_gop` | no result: stopped after 100 s by the command around it | | | | | |

**Against the pass marks: not passed yet.**

| Mark | Result |
|---|---|
| `phone` drops under 1 % | met |
| Scrubbing at least 15 pictures/s | met |
| Sound within 40 ms | met on the four clips measured |
| `phone` near picture within 250 ms every time | missed by 8 ms, once |
| Exact frame within 600 ms every time | the finished seeks met it; one timed out. In two such cases in `rotated` the player had the right picture, but no drawing of it was logged: either a missed redraw or a fault of the measurement |
| `long_gop` | not measured |
| Exact frame number, all clips | not measured: the number is read back only when another frame is drawn, and after a seek none is. `measure_seeks` must ask for one more |

Two wrong frames are reported for `vfr`; they are its two timeouts, which count as wrong. Its dropped frames have no pass mark; they are probably pictures that fall between the nominal frame times.

**Found by this test:** while playing, almost nothing was drawn (99.8 % dropped in `hlg`). `QQuickRhiItemRenderer::update()` draws again without calling `synchronize`, so the player was never asked for the next picture. The editor's preview had the same code. Both items now ask through `QQuickItem::update`; `window_test.cpp` has a test for it, which needs a real window (`QT_QPA_PLATFORM=cocoa`).
