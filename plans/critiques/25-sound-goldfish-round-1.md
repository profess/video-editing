# Goldfish review of plan 25, round 1

**Reviewed:** working-tree file `plans/25-sound.md`, git blob `3637a0645e5047f82ee80f64d7ece2b251344206`, on commit `e497c9c`, 2026-12-30, by a fresh agent that got only the path of the plan and the review rules.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish review: plans/25-sound.md

**Verdict: changes needed.** The design fits the code and nearly all measured values are right. Six points would lead to wrong behaviour or a stuck implementer. All can be fixed in the text.

| Step | Verdict | Findings |
|---|---|---|
| 1 `SoundFilter`, limiter, speed | changes needed | 1, 2 |
| 2 Effects, pan, channels | changes needed | 1, 3 |
| 3 Tracks, ducking | changes needed | 4 |
| 4 Loudness, agent | changes needed | 5, 6 |
| 5 Window, documents | ready once 4 is settled | minor 13 |

## Phase 1: documents only

### Comprehension

- **Document:**
  - A clip gets up to 8 ordered `sound_effects` (14 types), `pan_percent` and `channels`.
  - Video and audio tracks get volume, pan and `duck_percent`.
  - The project gets `sound.volume_percent`.
  - Usual values are absent.
- **Operations:** `set_sound_effects` (add, replace, remove) and `set_master_volume` are new. `set_clip_properties` and `update_track` are extended.
- **Playback:** FFmpeg chains run in `SoundFilter`, between reader and mixer.
  - Per clip: channels, speed, effects, volume, pan.
  - Then track volume, ducking, track pan, sum, master, limiter.
  - Export uses the same mixer. Clips from 25 to 400 % are heard.
- **Agent:** `level_clips` and `set_loudness` work out volumes from the loudness index.
- **Window:** `ClipSound.qml`, a track popover, "Match loudness" and a "Loudness…" dialog.
- **Order:** filter, limiter and speed; effects; tracks; loudness and agent; window and documents.
- **Left out:** fade shapes, room tone, buses, surround, plug-ins, effects on tracks or master, voice isolation.

### Questions I would have to ask

1. Which loudness is `now` in `level_clips`: the source's, or the clip's with its volume?
2. What does the filter hear before the clip's in point?
3. Is half a second of running in enough for an echo of 1000 ms, which repeats at 2000 ms?
4. How can `pitch` and speed give equal samples after a jump?
5. What does "clips with speech" mean without a transcript? What happens to a silent clip or one at volume 0?

## Phase 2: findings against the code

### Blocking

**1. §4.9, jump test: it can't pass for `pitch`, speed or long echoes.**
- `atempo` aligns itself anew after each start. I compared running in for half a second with playing from 0. The largest difference was 0.53 to 0.86 for `pitch`, and 0.05 to 0.78 for four `atempo` rates between 1.03 and 3.99.
- `echo` at 1000 ms differed by 0.31, because its second repeat needs 2 s. Preview after a jump would then differ from export.
- `reduce_noise`, the one the spec excludes, stayed within 0.001 on my signal.
- *Fix (§4.2):* "Running in takes the longer of 24000 samples and the chain's longest echo (2t); `SoundChain` gets `run_in`."
- *Fix (§4.9):* "Equal within 0.001 for all but `pitch`, `reduce_noise` and speed; for those, a burst lies within 30 ms."

**2. §4.3, "`find_issues` uses the same words": this is wrong.**
- `find_cut_words` reads the source index and converts with `offset = timeline_start_ms - source_in_ms` (`src/footage/edit_issues.cpp:65`), ignoring speed.
- Today `is_silent` skips these clips. After the change it reports wrong times to the agent and the user.
- *Fix:* "In `find_cut_words`, convert the word's times with the clip's speed (`timeline_at` limits to the clip)." Add a test at 200 %.

**3. §4.2, echo and room play sound that was cut out.**
- The filter is fed from half a second before `from`, and only "outside the file" is silence.
- So a word removed just before a cut is heard as an echo in the next clip, for example after `cut_fillers`.
- *Fix:* "With `echo` or `room` in the chain, the source is silent before the clip's in point." Add a test: a burst just before the in point leaves no echo.

**4. §4.5, two places that must change are missing.**
- `settings_of` in `src/operations/compare.cpp:70` lists track settings by hand, and nothing compares project fields. A proposal that only ducks a track or sets the master volume would show no change in the review.
- `get_project` returns only settings, duration, timeline, tracks, clips and texts (`read_tools.cpp:58`). The outline and `changes_view` copy fixed fields (`project_view.cpp:71`, `:110`). So the agent never sees `sound.volume_percent`. Track fields do appear by themselves.
- *Fix:* name both files. Say how a project change is shown (a new `DocumentChange::Item::project`, "Volume of the video"), and that `sound` is in all three views when set.

**5. §4.6, `level_clips`: the formula and its function don't match.**
- `round(volume · 10^((target − now)/20))` is right only if `now` includes the clip's volume. The only per-clip function, `loudness_of`, excludes it.
- Example: source -20, volume 200, target -14. With `loudness_of` the result is 400, and it changes on every call.
- *Fix:* "`round(100 · 10^((target − loudness_of(source))/20))`; track and master volume don't count. Clips that are muted, at volume 0 or without a loudness are skipped, with a note." As written, volume 0 becomes 1.
- Also define speech: "has words in `map_to_timeline`; without a transcript: no requests, and a note."

**6. §4.7, the prompt keeps an instruction that contradicts ducking.**
- `system_v4.md:36` says: "Make the music quieter while someone speaks: volume_percent on the music clip, with keyframes before and after the speech." The new evaluation case forbids those keyframes.
- The text the spec wants replaced, about silent clips with a speed, isn't in the prompt. It is in two descriptions in `set_clip_properties.cpp` and a caption in `ClipProperties.qml:82`.
- *Fix:* "Delete line 36; change both descriptions and remove the caption."

### Minor

7. **§4.9, speed test at 50 %.** A burst starts 55 to 59 ms early, though its middle is only 17 to 29 ms early. At 25 % it is about 150 ms and 42 to 75 ms. Say that the middle is measured, and mention the early start in §4.3 as accepted.
8. **§4.9, limiter test.** "At most 2 equal neighbours" depends on pitch: none at 440 Hz and 1 kHz, but 13 at 100 Hz and 35 at 60 Hz. Name 440 Hz.
9. **§4.6, effects change the loudness.** On synthetic speech, the spec's own "clean up" chain raised loudness by 2.0 LU (-19.9 to -17.9). The following `level_clips` then misses by that much. `channels` and pan aren't mentioned in the estimate either. Add a note to the tool's answer when such settings are present, or include a fixed correction.
10. **§4.9, present tests that must change** aren't named. `audio_plan.json:50` (clip `c3`), `footage_test.cpp:295` and `:440` expect clips with a speed to be silent. `export_test.cpp:153` has a 200 % clip under the sound it compares, so check it too.
11. **§4.2, "the export names the file".** `check_sound` (`export_video.cpp:88`) only opens a `SoundReader`. Say that it also builds each entry's chain; otherwise a filter error exports silence.
12. **§4.6, planned edits.** `ToolRunner::cut` always answers with `ranges` and `removed_ms` (`tool_runner.cpp:109`). Point to the `PlannedEdit` change in plan 23 §4.6, and say who does it if plan 23 isn't built.
13. **§4.8, layers.** `app` may not include `footage/` (`layers_test.cpp:30`). Name the function in `agent/` that gives the dialog its estimate.
14. **Read first** should list plan 21 §4.2, §4.4 and §4.6. Steps 2 and 5 can't be built without them.
15. **Step order.** `chain_of` in step 1 takes `SoundEffect`, which arrives in step 2. Move the struct to step 1, or add the parameter in step 2.
16. **§4.3, cost of starting.** Running in adds up: limiter 0.5 s, ducking key 1.5 s, effects 0.5 s. Up to 2.5 s before the playhead is mixed, including clips that have ended. Measure the 50 ms bar also with ducking and many short cuts.

## Test values recalculated

I used Homebrew's FFmpeg 9.1, whose libavfilter version (12.8.100) matches the app's build. All the filters used are in our library.

**Correct**

| What | Result |
|---|---|
| `bass` 100 | +14.72 dB at 40 Hz, 0 at 1 kHz |
| `remove_hum` 80 | -33.6 dB at 50 Hz, -1.38 dB at 440 Hz |
| `telephone` | -19.1 dB at 100 Hz, -0.07 dB at 1 kHz |
| `afftdn` delay | 1200 samples |
| `pitch` 12 on 440 Hz | 880 Hz; the burst's middle up to 20 ms early |
| Limiter | samples below the limit identical; 239 samples late without `latency=1` |
| Chains | accepted at least, usual and greatest values |
| Ducking | 0.25 reached at 1.12 s, 1 again at 2.95 s (spec: 2.96 ±10 ms) |
| Loudness | 200; -16.99; 141; -26.02 |
| Mono against stereo | the same loudness, so the index suits mono files |

**Wrong or incomplete:** the jump test (1), the speed test at 50 % if the start is measured (7), the limiter test at low tones (8).

## What I did not check

- Nothing was built and no tests were run. The chains ran through the `ffmpeg` tool, not through a `SoundFilter`.
- Time per chain (3 to 25 ms), the 5 % of a core and the 50 ms start.
- The 1.5 LU comparison with a real export, and the -20.0 gating case on real windows.
- How anything sounds, the QML layout, and the evaluation cases with a model.
- Plan 23 only where this spec points to it; plan 29 not at all.
