# Long videos: baseline, 2026-12-22 and 2026-12-25

Evidence for [15-long-videos.md](../15-long-videos.md). M1 Pro, 16 GB, mains power, `app-release` build with uncommitted changes. **Other work was running (load 5 to 16), so times are upper estimates.** One run each. No network: captions were not measured. No window was opened: playback, export and the timeline's drawing were not measured.

**Files,** all generated: `hour.mp4` is 1 h of 720p30 H.264 with varied synthetic speech (8,207 words, 579 sentences, 351 silences); `phone10.mp4` is 10 min of 4K60 HEVC with a keyframe every second.

## Indexing today

| Step | File | Time | Peak memory |
|---|---|---|---|
| Silences | 1 h | 1.9 s | 25 MB |
| Transcript | 1 h | 179 s | 1.4 GB |
| Shots | 1 h, 720p30 | 21.6 s | 70 MB |
| Shots | 10 min, 4K60 | 231 s (855 s of processor time) | 565 MB |

An hour of 4K60 would take about 23 min for the shots alone (extrapolated). The stored index of the hour is about 0.5 MB.

## Transcribing in parts

Cut in the middle of a silence near each mark, without overlap. "Match" is the share of recognized words that agree with the script that was spoken.

| Hour, clean speech | Match | Time |
|---|---|---|
| In one piece | 87.4 % | 179 s |
| 12 parts of about 5 min | 87.6 % | 186 s, about 15 s each |
| Parts of about 1 min | 87.9 % | 220 s |

Word ends in the 5-minute parts differ from the whole by 10 ms (median) and 52 ms (95 %); the worst by 1.8 s.

With pink noise under the speech, the detector finds **no silence at all**. 20 min of it in parts of 2 min, 9 edges:

| Where it is cut | Match | Edges at which the words differ |
|---|---|---|
| Quietest 300 ms within 15 s of the mark | 87.9 % | 4, by one or two words each; one of them only in spelling |
| Exactly at the mark | 87.9 % | 8, by up to five words |

The whole file scored 85.0 %, so parts don't cost accuracy here.

## Finding shots faster

60 s of 4K60 HEVC:

| Method | Time | Processor time |
|---|---|---|
| Every frame, in software (today) | 24.7 s | 89 s |
| Every frame, VideoToolbox, scaled in software | 32.5 s | 27 s |
| Every frame, VideoToolbox, scaled by the GPU | 32.9 s | 2.8 s |
| Keyframes only | 4.1 s | 4.2 s |

Keyframes first, then every frame only between two keyframes that differ (`scdet`'s `mafd` of at least 8):

| File | Keyframe distance | Cuts found | Decoded fully |
|---|---|---|---|
| 4K, 56 s | 1 s | 14 of 14 | 21 of 56 s |
| `event` looped, 5 min | 7.5 s | 40 of 40 | everything |
| 4K, 25 s, many cuts | 5 s | **0 of 44** | nothing |

So it works only when keyframes are close together. **Not tested on real handheld footage,** where keyframes may always differ.

## Many clips

| Clips | Cutting them | One ripple trim | Document | `get_project` result | Footage of the timeline | Finding issues | Updating a list model |
|---|---|---|---|---|---|---|---|
| 101 | 2.7 ms | 0.1 ms | 14 KB | 26,560 characters | 2 ms | 1 ms | < 0.1 ms |
| 501 | 9.4 ms | 0.4 ms | 70 KB | 130,433 characters | 5 ms | 5 ms | 0.4 ms |
| 1,001 | 27 ms | 0.7 ms | 139 KB | 261,264 characters | 9 ms | 9 ms | 1.2 ms |
| 2,001 | 101 ms | 1.6 ms | 278 KB | 522,198 characters | 18 ms | 19 ms | 4.7 ms |

The last three columns used exactly 100, 500, 1,000 and 2,000 clips. Saving the hour's index takes about 2.5 ms.

## Opening a clip for playback

20 random places per file, with the app's `VideoSource`:

| File | Opening the file | Until the exact picture | Worst |
|---|---|---|---|
| 1 h, 720p30, keyframes 7.5 s apart | 26 ms | 274 ms | 675 ms |
| 10 min, 4K60 | 49 ms | 356 ms | 541 ms |

Medians. The preview opens clips 1.5 s ahead, so one clip at a time is in time; several very short clips in a row were not tested.
