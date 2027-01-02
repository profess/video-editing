# Results: files made from originals (plan 29)

2027-01-02. [Plan](../29-files-from-originals.md). Everything is built except §4.8a (masks on a stabilised clip), which needs plan 28. Decisions: D-P29-1 to D-P29-3.

## Tests

All tests of the preset `app` pass: 293, of which `Window.DrawsNewPicturesWhilePlaying` was skipped, because it needs a display. New: case tables for `set_processing`, recipes and ranges, the calm path, each maker on a small file, the cache with its limit, preview and export with made files, the maker in the background, a waiting export, the window's controls.

## Trial of smooth slow motion (§4.7)

Passed, so it is built. A small program with Apple's frame rate conversion on public clips of people running and walking. 4K was enlarged from a smaller clip.

| | One picture in between | Three | A second of source |
|---|---|---|---|
| 1080p60 | 62 to 75 ms | 75 ms | about 4.5 s, twice the pictures |
| 4K30 | 214 to 310 ms | 219 to 407 ms | about 6.6 s, four times the pictures |

The limit was 10 s. Arms and legs stayed whole. The first start took 13 to 15 s, later ones 0.5 s.

## Speed and size

`editor-cli make` in the release build on an M1 Pro with macOS 26.5. **Other builds ran at the same time** (load 11 to 22), so the times are rather too long; each was measured once. Seconds of work per second of source are the same as minutes per minute. Ranges were 1 to 4 s long and include the start.

| Recipe | 1080p60 | 4K60 |
|---|---|---|
| `deinterlace` (interlaced 30 fps, debug build) | 0.4, 68 Mbit/s | 1.2, 137 Mbit/s |
| `noise=30` | 1.7, 70 Mbit/s | 1.6, 179 Mbit/s |
| `stabilise=50` | 1.6, 83 Mbit/s | 4.6 and 4.8, 220 Mbit/s |
| `smooth=2` | 5.3, 125 Mbit/s | 27 for one second, mostly or partly the first start; 322 Mbit/s |
| `smooth=4` | 5.4, 191 Mbit/s | not measured |
| `voice=100` | 0.03, about 1 Mbit/s | |

- **4K60 with smooth slow motion is slow.** From the trial about 13 s per second of source is to be expected, over the 10 s that the plan set for 1080p60 and 4K30.
- **The files are large**: a minute of stabilised 1080p60 is about 0.6 GB, of 4K60 1.6 GB. The cache of 20 GB holds about 12 minutes of the latter.
- **Stabilising takes 77 to 80 ms per picture at 4K**, over the 60 ms at which the plan wanted to measure only every second picture. That wasn't done: the measurement works on pictures 960 wide at any size, and at 1080p everything together takes 26 ms. So most of the time at 4K is reading and encoding, and leaving out measurements would save little and follow quick shaking worse.

## Quality

Only made-up or public material: no shaky or dark phone footage was at hand, and **nobody has listened to the sounds**.

**Encoding once more** (`noise=1`, which changes almost nothing) costs little: 45 dB to the original at 1080p60.

**Stabilising**, a public clip of runners with a made-up hand shake, movement between pictures in the first 2 s, measured with OpenCV, 960 wide:

| | Movement | Change of the movement | Turn |
|---|---|---|---|
| Original | 3.4 px | 1.5 px | 0.065° |
| `stabilise=50` | 1.6 px | 0.9 px | 0.032° |
| FFmpeg's `deshake` | 3.5 px | 4.3 px | 0.173° |

`deshake` made it worse. These 2 s include the start, where the plan's mirroring calms less.

**Picture noise**, made-up noise on a darkened public clip, likeness to the clean picture in dB (brightness only):

| | Without | 30 % | 60 % | 100 % |
|---|---|---|---|---|
| Little noise, people walking | 40.1 | 40.6 | 39.7 | 37.1 |
| Little noise, nothing moves | 40.1 | 43.3 | 47.9 | 48.3 |
| Medium noise, people walking | 34.7 | 34.9 | 35.5 | 35.3 |
| Medium noise, nothing moves | 34.7 | 35.3 | 38.2 | 41.8 |
| Strong noise, people walking | 28.6 | 28.6 | 28.8 | 29.4 |

It works well where nothing moves and hardly where something does. At 100 % it costs detail in moving things. The plan's numbers were kept: a stronger scale makes moving parts worse. The agent's prompt promises nothing about picture noise.

**Voice**, a spoken sentence of the Mac's voice mixed with each sound, `voice=100`:

| Mixed with | Speech against the rest, before | After | Level in the pauses, before | After |
|---|---|---|---|---|
| Wind | 1.4 dB | 8.8 dB | −16 dB | −54 dB |
| Hiss | 14.9 dB | 15.7 dB | −31 dB | −62 dB |
| Music | 4.7 dB | 11.3 dB | −22 dB | −56 dB |
| Echo | 2.0 dB | 2.4 dB | −29 dB | −39 dB |
| Nothing | | 15.4 dB | −68 dB | −73 dB |

Against echo it does nothing useful and makes the speech two thirds quieter. So the agent may promise it for wind, noise and music, and its prompt says that it doesn't help against echo. The length stayed right.

## Evaluation

`gemma4-12b` on NRP, two runs each, only the affected cases, no full run.

| Case | Result |
|---|---|
| 26 "The first clip is shaky, fix that" | 2/2 |
| 27 "One can hardly hear the speaker over the wind" | 2/2, and 2/2 after the sentence on echo |
| 13 background, 14 vignette (old cases) | 2/2 each, before the sentence on echo |

## Not done

- The checks by hand on real footage: a walk with a phone, speech in a street, looking at and listening to the results.
- Closing the app during the work and opening it again was not tried by hand. The tests cover that stopped work leaves no file; after a crash the half-made file keeps the ending `.part`, which is never looked for.
- The settings for the cache are tested, but nobody has looked at them on a screen.

## §4.8a: masks on a stabilised clip (2027-01-02)

Built: `moves` and `has_moving_mask` in `src/document/masks.*`, `check_steady` in `src/operations/support/steady.*`, its calls in `set_processing`, `set_mask` and `copy_properties`, the sentence for the user, the disabled slider "Stabilise" with its two lines, and the sentence of the prompt about still areas. What concerns `blur_faces` and `follow_face` is in the chapter on part 4 of the [results of plan 28](28-masks-and-tracking.md).

Tests: 12 cases in `tests/cases/operations/steady_masks.json`, 40 clips of which one has blurred faces in `operations_test.cpp`, the sentences in `timeline_test.cpp`, and the slider in `window_test.cpp`.
