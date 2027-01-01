# Goldfish review of plan 29, round 1

**Reviewed:** working-tree file `plans/29-files-from-originals.md`, git blob `ff1fb6ae5adedd56aacb30e55063512398f333e2`, on commit `a387558` with the uncommitted changes of other work, 2027-01-01. I am a fresh reader with no part in the discussion.
**Scope:** the whole plan, first review. Nothing in the repository was changed, built or tested. Small programs outside the repository checked the numbers, Apple's voice unit and two FFmpeg filters (Homebrew's FFmpeg 9.1, the same version as in our build).

## Verdict: changes needed

The design is good and fits the code: the document holds the wish, the files are a cache, and the playback rules stay as they are. But four points give wrong pictures or can't be built as written. Ten more should be fixed first. Two of these need a decision by the user.

| Step | Could I start now? | Findings |
|---|---|---|
| 1 Mechanism, deinterlacing | No: B1, B2 | B1, B2, S1, S6, S7, S8, M1, M2, M3, M7 |
| 2 Voice | No: its test can't pass (B3). The rest is clear. | B3, M4 |
| 3 Stabilising | No: B4, S2, S3 | B4, S2, S3, S4, M5 |
| 4 Noise, slow motion | Noise yes, after step 1. Slow motion: the trial program yes, the rest after S5 and S6. | S5, S6, M6, M8 |
| 5 Operation, agent, window, documents | Nearly: S9, S10 | S6, S9, S10, M9 |

## Comprehension

- **What it does:** a clip can be stabilised, freed from picture noise and interlacing, given more pictures for slow motion, and reduced to its voice. These take too long to do while playing, so the app makes files in the background.
- **Document:** `Clip.processing` holds five optional values, the recipe. It never names a file.
- **Cache:** files lie in `~/Library/Caches`, named by a hash of the original, the recipe, the range and the maker's version. Any file can be deleted and made again. The limit is 20 GB.
- **Range:** the clip's source range plus 2 s on both sides, out to full 10 s. Small trims need no new file.
- **Playing:** a made file keeps the original's times, moved by a known start. Only the engine opens another file. Until it is ready the original plays, and the export waits.
- **Making:** one thread, one file at a time, the selected clip first. A picture file and a sound file are separate.
- **Methods:** `bwdif`, `atadenoise`, Vision plus our own calm camera path, Apple's frame rate conversion (macOS 15.4), and Apple's voice isolation (macOS 13).
- **Order of the steps:** mechanism with deinterlacing, voice, stabilising, noise and slow motion, then operation, agent and window.

**Questions I would have to ask:** may the picture jump in size at a split (S2)? What happens with smooth slow motion on a Mac that can't make it (S6)?

## Blocking findings

### B1. §4.2, §4.3: the start of a made file is not the start of its range

- **What is wrong:** the plan never says where `starts_at_ms` comes from. `find` has only the request, so the obvious value is `range.start_ms`. But the first picture at or after that time is often later.
- **Evidence:**
  - All readers count from the file's own start: `src/engine/video/video_decoder.cpp`, `to_us` and `s.origin`; `src/media/libav.hpp`, `origin`. So the first picture of a made file is at time 0, even if it was written at 10 ms.
  - First picture after the range's start, and whether the wrong picture is then closest:

| Rate | 10 s | 20 s | 30 s | 40 s | 50 s | 60 s |
|---|---|---|---|---|---|---|
| 59.94 | 10.0 ms, **wrong** | 3.3 | 13.3, **wrong** | 6.6 | 16.6, **wrong** | 9.9, **wrong** |
| 29.97 | 10.0 | 20.0, **wrong** | 30.0, **wrong** | 6.6 | 16.6 | 26.6, **wrong** |
| 23.98 | 10.0 | 20.0 | 30.0, **wrong** | 40.0, **wrong** | 8.3 | 18.3 |

- **What goes wrong:** clips are one picture off, for the most common camera rates. The test in §4.9 wouldn't show it with a fixture of 25, 30 or 60 fps, because there the difference is 0.
- **A second gap:** `run_filters` gives its sink only the frame (`FrameSink`, `src/media/media_file.hpp`), not the time base. `bwdif` changes the time base (`yadif_common.c` halves it), so the maker can't know a picture's time.
- **Suggested wording:** "`starts_at_ms` is the time of the first picture (for sound: of the first sample), rounded to ms. It is stored with the file, in its name or its metadata, so that `find` knows it after a restart. `FrameSink` also gets the picture's time in µs." Add a test at 59.94 fps with a start of 10 000.

### B2. §4.3, §4.4: nobody is named who keeps the map of made files right after an edit

- **What is wrong:** the plan renews the map only "when a file is ready". The map is by clip id, and an entry belongs to one source range and recipe.
- **Evidence:** every edit, undo and proposal goes through `EditorSession::refresh` to `Playback::show` and then `Preview::set_project` (`src/app/editor/editor_session.cpp:255-260` and `:668`; `src/app/editor/playback.cpp:131`). `Playback::show` has no such map. None of these is named.
- **What goes wrong:** the user slips a stabilised clip from 10-15 s to 40-45 s. The old entry still points to the file for 0-20 s. The store then holds that file's last picture (`PictureStore::closest`, `last_`), so the clip stands still and counts as exact. After a split, the new half has no entry and jumps back to the original, although its file may exist.
- **Suggested wording:** "`Playback::show` gets a `MadeByClip`. `EditorSession` builds it anew for the shown document at each call, with `MadeCache::find` for each clip with a recipe. The hash of an original is kept per file, size and change time, so that this reads no media on the UI thread." Add a test: slip a clip out of its made range, and the original is shown at once.

### B3. §4.9: the click in the voice test is removed by the voice unit

- **Evidence:** I ran `AUSoundIsolation` as §4.5 describes, at 100 %, on macOS 26.5:

| Input at 1.000 s | Peak before | Peak after |
|---|---|---|
| click of 1 ms | 0.8 | 0.0000 |
| 1 kHz for 20 ms | 0.8 | 0.0003 |
| `sound.m4a` from the fixtures, loudest place | 0.318 | 0.0078 |

- **What goes wrong:** the test can't pass. Removing clicks is what the unit is for.
- **What is right:** the unit, both parameters and macOS 13 are in the SDK headers. `latency` was 56.4 ms, and after cutting it off, the loudest place of a spoken sentence was where it was before (0.1 ms).
- **Suggested wording:** "Delay: run it with `isolate_voice_percent` near 0, where the click stays (check this once), or with a short spoken sentence as a fixture, whose loudest place must stay within 2 ms. Length: as many samples as the range asked for."

### B4. §4.2, §4.6: the allowed folders don't contain what stabilising needs

- **What is wrong:** §4.6 draws "from and to `CVPixelBuffer` in the decoder's format". The decoder that gives them, `VideoDecoder`, is in `src/engine/video/`. `processing` may include only `document` and `media`, where `run_filters` decodes in software and gives `AVFrame`s.
- **Also open:**
  - After `bwdif` and `atadenoise` the pictures are `AVFrame`s in any case. The conversion to a `CVPixelBuffer` exists only as a private function in `video_decoder.cpp` (`State::pixels`).
  - Pictures from `VideoDecoder` aren't upright; those of `run_filters` are.
  - Stabilising needs all movements of the range before it can draw the first picture. So there are two runs over the file, including the earlier filters. The plan doesn't say so, nor how progress is divided.
- **What goes wrong:** `tests/layers_test.cpp` fails, or each implementer invents another way.
- **Suggested wording:** "Pictures always come from `run_filters`, upright. `src/media/` gets a function that copies an `AVFrame` into a `CVPixelBuffer` (NV12 or P010), taken out of `VideoDecoder`. Stabilising reads the range twice: once to measure (small and gray, after the filters before it), once to draw. Each is half of the progress."

## Should fix

### S1. §4.1: a long or fast transition shows more than the range holds

- **Evidence:** a transition may be as long as the shorter clip (`longest_transition`, `src/document/transitions.cpp`). During it, a clip shows its source for half the transition times its speed beyond its edges (`source_frame`, `src/playback/scene.cpp`). Speeds go up to 1600 %.
- **Example:** 12 000-18 000 with a dissolve of 6 s on both sides shows 9000-21 000. `made_range` gives 10 000-20 000. The first and the last second stand still, while the original would move.
- **Fix:** give `made_range` the time shown beyond both edges (from `active_transition` of this clip and of the next one, times the speed), and add the 2 s to that. A clip alone isn't enough as input. Add the example as a test.

### S2. §4.1, §4.6: a stabilised clip changes its size at a split — *needs a decision by the user*

- **What is wrong:** the enlargement `z` is the smallest that fits all pictures of the file. Two halves of a split clip have different ranges, so different files and a different `z`.
- **Evidence:** with a made-up walking camera of 60 s and a split at 28 s (ranges 0-30 and 20-60): `z` 1.029 and 1.038 at 50 %. The path itself agrees within 0.5 pixel. With one strong shake in only one range, the difference can be the whole 12.5 %.
- **What goes wrong:** the picture jumps at a cut that should be invisible. The agent's `cut_silences` makes hundreds of such cuts. Trimming over a 10 s border changes the size too.
- **Choices:** (a) `z` depends only on the strength, `1 + 0.25·a`: always steady, but it always cuts off that much; (b) leave it, and say so. I would expect (a).

### S3. §4.6 and §5 contradict each other on failed pairs

- **Evidence:** §4.6 point 1: "If Vision fails … a new part begins". §5: "Such pairs count as no movement; if over a fifth fail, the clip says that it can't be stabilised".
- **What goes wrong:** with the first rule, one dark picture splits a shot into two parts with different sizes, so it jumps. With the second it doesn't.
- **Fix:** keep the rule of §5 for failures, and begin a new part only for a shift over 15 % or a shot boundary. Repeat it in §4.6, and add both to the tests.

### S4. §4.9: no test would notice stabilising in the wrong direction

- **What is wrong:** only `camera_path` is tested. Which way Vision's matrix points, where its origin is (bottom left), and the scaling from 960 wide to the full size are all in `stabilise.mm`.
- **What goes wrong:** with one wrong sign the shaking doubles, and every test passes.
- **Also:** the test "what is left is under 1 pixel" holds only in the middle (0.002 pixel). At the ends of a part the mirrored path passes through the last value, so nothing is corrected there: up to 5.9 pixels if the movement starts at 0, and 10 if it starts at its peak.
- **Fix:** a test that moves a textured picture by known amounts, stabilises the file, and measures less movement than before (skip it where Vision is missing). Add "more than 3.3 s from the ends" to the calculation's test.

### S5. §4.1, §4.7: the recipe for slow motion doesn't say how many pictures

- **Evidence:** §4.7 makes 4 times the pictures under 50 % and twice from 50 to 99 %. §4.1 and §4.9 want "the same text for the same fields", and the recipe is part of the file's name.
- **What goes wrong:** going from 60 to 40 % finds the old file with twice the pictures. Nothing makes the new one.
- **Also:** footage of 240 fps at 50 % in a project of 60 fps already has enough pictures. The rule would make 480 per second for nothing.
- **Fix:** put the factor into the text (`smooth=2`, `smooth=4`). Work it out from the source's rate, the speed and the project's rate, and leave it out where `rate · speed` already reaches the project's rate. `recipe_of` then needs these values.

### S6. §4.4, §4.8: a project with smooth slow motion on a Mac that can't make it — *needs a decision by the user*

- **Evidence:** the operation is refused there, but §2 says that a project moved to another Mac works. The document still has `smooth_motion`, so the file is wanted and can never be made.
- **What goes wrong:** the export waits or fails, although the clip could be exported with its usual pictures. If the clip is also stabilised, that is lost too, because both are in one file.
- **Choices:** leave slow motion out of the recipe where it isn't possible and show a note on the clip (I would expect this), or refuse the export until the user switches it off.
- **Also name how the flag gets there:** `replay_group` in `src/operations/apply_group.cpp` and `Project::commit` in `src/project/project.cpp:81` build their own `EditContext`. Without the flag there, every such edit is refused on saving, although `EditorSession::context()` has it.

### S7. §4.3, §4.4: the export needs to know which clips lack a file

- **Evidence:** a `MadeByClip` without an entry for a clip means both "has no recipe" and "its file is missing". `check_sound` (`src/export/export_video.cpp`) looks at each asset once and at the original only. The mixer plays what it can't read as silence.
- **What goes wrong:** a voice file that was deleted exports as silence, or a missing picture file exports the original without a word.
- **Fix:** "The export compares `recipe_of` with the map, and fails for each clip that lacks a file, except those in `ExportRequest.use_original` (from 'Export with the original'). `check_sound` opens the made sound of every clip." Say also that switched-off clips, hidden tracks and muted sound neither wait nor are made.

### S8. §4.2, §4.8: files can be deleted while an export needs them

- **What is wrong:** `trim` keeps "those in use", and "Empty now" empties everything. An export has its own copy of the document and opens files only when it reaches a clip.
- **What goes wrong:** the user exports, then changes a strength or presses "Empty now". A file that the export hasn't opened yet is gone, and it fails after minutes.
- **Fix:** `keep` holds the files of the open document and of a running export. "Empty now" leaves these, or is off while exporting.

### S9. §4.8: `copy_properties` and other places that list a clip's fields aren't named

- **Evidence:**
  - `src/operations/edits/copy_properties.cpp` copies named fields, and "Paste properties" uses it. `processing` would be dropped without a message.
  - `has_video_properties` (`src/document/properties.cpp`) is the guard for audio tracks in `invariants.cpp:25`. It must know the four picture fields, but not the voice.
  - `src/operations/describe.cpp` words the operation for history and review. `tests/operations_test.cpp:171` counts the operations. The schema snapshot changes.
- **Fix:** name them. For `copy_properties`: the voice goes with `sound`, the picture fields with `look`, or a new part `processing`.

### S10. §4.7, §4.8: two things are asked of code that can't know them

- **Shots:** "At a cut inside the file (layer `shots` …)". Neither `MadeRequest` nor `make` carries shots, and `processing` may not include `footage`. The index may also come later than the file, so one name would stand for two results. **Fix:** use only the difference between the two pictures, and give its limit.
- **The answer of the tool:** `set_processing` is an ordinary operation. `ToolRunner::edit` answers with `created_ids` and the project, for all operations alike (`src/agent/tool_runner.cpp`). **Fix:** say that `ToolRunner::edit` adds `seconds_to_prepare` if clips with a recipe changed, or drop the sentence; the prompt already says that it takes a while.

## Minor findings

- **M1. §4.3: falling back to the original.** `SourcePool::get` opens anew whenever a clip's path changes. Asking for the made file, then for the original after an error, would switch back and forth on each drawing. Say that `Preview` remembers made files that failed until the next `set_project`.
- **M2. §4.9: `interlace` isn't in our build.** It needs GPL (`CONFIG_INTERLACE_FILTER 0`, `CONFIG_GPL 0`). The test must use a small committed file made with the `ffmpeg` tool, with its pictures marked as interlaced, or `deint=interlaced` does nothing. Name it in `tests/AGENTS.md`. All other filters and encoders of the plan are in the build: `bwdif`, `atadenoise`, `deshake`, `negate`, `hevc_videotoolbox`, `alac`.
- **M3. §4.2: colour tags.** "With the same colour tags if the original has 10 bits" reads as if 8 bits lose them. An HD file tagged BT.601, or one with full range, would change its colours. Write: tags and range are always those of the original.
- **M4. §4.5: stereo becomes mono.** With the mean of both channels in, a clip at 20 % also loses its stereo. Say that this is meant, or mix the original back in ourselves.
- **M5. §4.8: how much is cut off.** An enlargement of 1.25 leaves 80 % of the width and height: a fifth of each, and 36 % of the area. "Up to a quarter of the picture" is neither.
- **M6. §4.7: noise from 1 to 9 % does nothing at 8 bits.** `atadenoise` rounds its limit down to 0; the output was identical at 5 and 9. Start from 10, or use `0.008 + 0.00072·p`. For the same reason, comparing an export at 1 % (§5) measures only the encoding, which is what is wanted there.
- **M7. §4.4: "The indexer goes first".** `Indexer` has only `busy()` and no signal that says which file it is done with. Name the signal. Say also that files the indexer gave up on don't hold the maker back.
- **M8. §4.7: `respondsTo` isn't in the SDK.** Probably `respondsToSelector:@selector(isSupported)` is meant, with `processorSupported` for macOS 15.4 to 25; the header marks it as the older name. Write that.
- **M9. Text that is out of date or depends on other plans.**
  - `VideoLayer.source_ms` exists (`src/playback/scene.hpp`); "otherwise add it here" can go.
  - Stills exist only after plan 24, and `reduce_noise` only after plan 25. Without plan 25 the prompt must not name it.
  - Plan 25 is ready and changes `Mixer` and the reading of sound. If it comes first, the made sound takes the place of the file before `SoundFilter`. One sentence is enough.

## The expected values in §4.9

- `made_range`: all three are right.
- `σ` at 50 % is 1.1 s: right. A movement of 6 Hz gets about 5500 times smaller in the middle, so "far over 1000" holds. The steady pan is left alone everywhere, also at the ends.
- Shaking: right in the middle only (S4). Voice: can't pass (B3).
- A new part at 20 %: agrees with the limit of 15 %.
- The mean after the least within ±0.5 s never exceeds the factor that fits, so no edge shows: right.

## The proposals of §6

| # | Clear enough to decide? | What depends on it |
|---|---|---|
| 1 Slow motion only from macOS 15.4, if the trial is good | Yes. Ask S6 with it. | The second half of step 4, `not_on_this_mac`, the switch |
| 2 A cache of 20 GB | Not quite. By the plan's own numbers this is 11 minutes of 4K or 42 of 1080p. Files in use are never deleted, so a project with a 30-minute 4K clip takes about 54 GB anyway. Say that to the user. | `trim`, the setting, the check of free space |
| 3 The export waits | Yes | The blocker in `ExportController`, S7 |
| 4 No changing of voices or faces | Yes | Nothing in this plan |

A fifth question belongs here: the size of a stabilised clip at cuts (S2).

## What I couldn't check

- Vision's matrix, its 17 ms per pair, and Apple's frame rate conversion. The headers confirm macOS 15.4, and up to 8192 × 4320.
- Whether Core Image without a working colour space really leaves HLG, PQ and values outside the usual range alone. §4.9 has no test for it. Comparing a still scene before and after stabilising would be one.
- The 30 and 8 MB per second at quality 80.
- Whether the voice unit exists on GitHub's machines.
