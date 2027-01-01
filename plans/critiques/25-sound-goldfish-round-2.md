# Goldfish review of plan 25, round 2

**Reviewed:** working-tree file `plans/25-sound.md`, git blob `8afbed9eded42b122ea9b73c4c08270d2df2381f`, on commit `094230e`, 2027-01-01. I am a fresh reader with no part in the discussion.
**Scope:** the whole plan. All findings below were fixed before I opened the round 1 report. Nothing in the repository was changed, built or tested.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

## Verdict: changes needed (narrowly)

The design fits the code, and nearly all expected values are right. All 16 findings of round 1 are worked in.

Two places that must change aren't named, and following the text as written would give wrong behaviour there. Both come from features built since (plans 22 and 23). Each fix is one or two sentences, and neither needs a question to the user. After that an implementer can go ahead. A further full round isn't needed, only a look at the changed passages.

| Step | Could I start now? | Findings |
|---|---|---|
| 1 `SoundFilter`, limiter, speed | Yes, after B1 | B1, M1, M2, M3, M4 |
| 2 Effects, pan, channels | Yes, after B2 | B2, M3, M6 |
| 3 Track volume, pan, ducking | Yes | M7 |
| 4 Loudness tools, agent | Yes | M5, M8 |
| 5 Window, documents | Yes | none of its own |

**Open point that doesn't decide the verdict:** proposals 2 to 4 in §6 (ducking by level, these 14 effects, limiter always on) aren't confirmed by the user.

## Comprehension

- **Document:**
  - A clip gets an ordered list of up to 8 `sound_effects` (14 types), plus `pan_percent` and `channels`.
  - Video and audio tracks get volume, pan and `duck_percent`.
  - The project gets `sound.volume_percent`.
  - Everything is absent at its usual value.
- **Clip sound:** a new `SoundFilter` in the engine puts an FFmpeg chain between a file's reader and the mixer. It hides the filters' delay. After a jump it starts early, so preview and export agree.
- **Order:**
  - Per clip: reader, channels, speed, effects, volume with fades, pan.
  - Then track volume, ducking, track pan, sum, master, limiter.
- **Speed:** clips from 25 to 400 % are heard with their pitch kept. Therefore their words and silences count on the timeline too.
- **Ducking:** done live in the mixer. The key is the sum of all tracks that don't duck, measured in blocks of 10 ms.
- **Echo:** it must not bring back sound that was cut out, except across a plain split.
- **Loudness:** a pure function estimates it from the footage index. `level_clips` sets clip volumes and `set_loudness` sets the master volume. Both are ordinary, visible edits.
- **Window:** a sound section in the inspector, a popover on the track header, "Match loudness" and a "Loudness…" dialog.

**Questions I would have to ask:** none for the user. From the documents alone I was unsure about three things, which are findings below:
- which loudness windows belong to a clip (M5);
- what "in point" means during a crossfade (M2);
- what the loudness tools answer (M8).

## Blocking findings

### B1. §4.3: captions still treat clips with a speed as silent

- **Evidence:** `speech_on` in `src/agent/tools/caption_tools.cpp:206` skips them: `if (is_disabled(clip) || speed_percent(clip) != 100) continue;  // as map_to_timeline`. It decides whether the window offers captions (`src/app/editor/editor_session.cpp:760`). §4.3 names only `map_to_timeline` and `find_cut_words`.
- **What goes wrong:**
  - A talking video is set to 125 %. It is now heard, and the agent's `make_captions` finds its words. The window still says "Captions: no speech was found on the timeline" and disables the command.
  - If only the sped-up clips aren't transcribed yet, the window says "ready", and captions are made with a part missing.
- **Suggested wording (§4.3):** "`speech_on` in `src/agent/tools/caption_tools.cpp` repeats the rule of `map_to_timeline` for the window. Put the rule (speed from 25 to 400 %) into one function in `src/document/properties.*`, and use it in `is_silent`, `map_to_timeline` and `speech_on`."
- **Suggested test (§4.9):** "captions are possible for a clip at 200 %."

### B2. §4.4: `copy_properties` doesn't copy the new sound settings

- **Evidence:** `src/operations/edits/copy_properties.cpp` copies named fields. The part `sound` is volume, mute and fades; the description at lines 26 to 28 says the same. "Paste properties" in the window uses it (`src/timeline/quick_edits.cpp:250-262`). The plan never mentions it.
- **What goes wrong:** the user gives one clip "Reduce noise" and pan -30, then copies its properties to ten clips. Volume and fades arrive; the effects and pan don't, and there is no message. The agent gets the same wrong result, although the tool says it makes clips "sound like another clip".
- **Suggested wording (§4.4):** "`copy_properties`: the part `sound` also copies `sound_effects`, `pan_percent` and `channels`, for both kinds of tracks. Its description says so. The part `effects` stays for the picture only. Clips without sound get them too, without an error, or pasting onto mixed clips would fail. Add a case to `copy_properties.json`."

## Minor findings

### M1. §4.1: `std::format` can't be used

- **Evidence:** the app targets macOS 13.0 (`CMakePresets.json:12`). Apple clang 21 then fails at `#include <format>`: "'to_chars' is unavailable: introduced in macOS 13.3". It fails with whole numbers only, too. `src/agent/json_text.cpp:81` records the same limit.
- **What goes wrong:** the code doesn't compile. The obvious replacements, `std::to_string` and `snprintf`, follow the process locale. A decimal comma would break the chain, because a comma separates filters.
- **Suggested wording:** "Written with a fixed point and 6 digits, independent of the system's language. Not with `std::format`, which needs macOS 13.3: round to millionths and write the whole and the fractional part as integers, or use a stream with the classic locale."

### M2. §4.2: "before the clip's in point" is wrong for a crossfade, and `continues` is too wide

- **Crossfade:** an entry with a crossfade begins before the in point (`source_start_sample = in − (cut − start)`, `src/playback/audio_plan.cpp`). Taken literally, a clip with an echo and a crossfade of 1 s is silent for the first 500 ms of it. The sentence in §4.3, "`source_start_sample` stays the source's in point", is loose for the same reason. Speed isn't affected, because crossfades exist only on audio tracks and speeds only on video tracks.
- **Muted piece:** a user splits out a swear word and mutes that piece. The next piece has an echo. All conditions of `continues` are met, so the muted word is heard as an echo.
- **Suggested wording:** "the source is silent before the entry's `source_start_sample`" and "Exception: if the clip before it … and is itself heard (not muted, switched off or at volume 0)".

### M3. §4.2: `run_in` is too short for several echoes

- **Evidence:** `replace` allows the same type twice, and delays add up along a chain. I compared a jump to 5 s with playing through, at amount 100 and 1000 ms:

| Chain | Largest difference (limit 0.001) |
|---|---|
| one `echo` (amount 30) | 0 |
| `echo` + `compress` | 0.019 |
| `echo` + `room` | 0.031 |
| `echo` twice | 0.12 |

- **What goes wrong:** the sound shortly after a jump differs a little from the export. It corrects itself while playing.
- **Suggested wording:** "`run_in` is half a second plus, for each `echo`, `2t`, and for each `room`, 97 ms." Add `echo` twice to the jump test.

### M4. §4.2 and §4.9: the accuracy of `atempo` depends on the length of the burst

- **Evidence:** middle of a 1 kHz burst against its ideal place, worst of 40 start positions:

| | 10 ms | 20 ms | 50 ms | 100 ms |
|---|---|---|---|---|
| 50 % | -35 | -39 | -24 | -14 |
| 25 % | -94 | -95 | -57 | -34 |
| 200 % | -18 | -14 | -11 | -7 |
| `pitch` 12 | -34 | -36 | -36 | -23 |

- **What goes wrong:**
  - The test "at 50: at 4.0 s ±30 ms" fails with a burst of 20 ms and passes with 50 ms. The plan doesn't give a length.
  - "`pitch` … up to 25 ms early" holds for the usual value 4, but at 12 it is up to 36 ms.
  - The test of a jump against playing from 0 passed in every case.
- **Suggested wording:** "burst: 50 ms of 1 kHz with soft edges" in §4.9, and "up to 40 ms early" for `pitch` in §4.1.

### M5. §4.6: which windows belong to a clip isn't said

- **Evidence:** window `i` holds the loudness of the 400 ms *around* `i · 100` ms (`src/analysis/loudness.cpp`, comment before the shift). `src/footage/footage.hpp` describes it as covering `[i·100, (i+1)·100)`. Whoever follows the header also counts windows that are half filled by what was cut off.
- **Example (measured with `ebur128`):** a quiet passage of 3 s at -26.0 LUFS between loud ones at -10.5. By the header's description `loudness_of` gives -22.7; with only the windows that lie fully inside, -26.0. `level_clips` would leave the clip 3.3 LU too quiet. The plan's tests use constant sound and wouldn't notice.
- **Suggested wording:** "Window `i` is about the 400 ms around `i · 100` ms. Count those that lie wholly inside the range; if there are none, the one nearest to its middle." Add this example as a test.

### M6. §4.1: amount 0 is both outside the table and allowed

- **Evidence:** the table says "a 1..100" for eight types. Below it: "`amount_percent` 0 is allowed for all with an amount". The check reads the table (`check_settings` in `set_effects.cpp`), so a table built as printed answers `value_out_of_range` for 0.
- **Suggested wording:** write `0..100` in the table, and "tested at 1, the usual and the greatest value" in §4.9.

### M7. §4.3: the new fields of `AudioPlan` need neutral values

- **Evidence:** the present mixer tests build an `AudioPlan` with entries only (`tests/preview_test.cpp`, `Mixer.*`), and §4.9 says they stay unchanged. `double master` has no default, and `tracks` would be empty while entries point to index 0.
- **What goes wrong:** silence, or a read outside the list, in tests that should pass.
- **Suggested wording:** "`double master = 1`. An entry whose track isn't in `tracks` is mixed as if its track had usual values."

### M8. §4.6: the answer of the loudness tools isn't given, and the pointer is out of date

- **Evidence:** `ToolRunner::cut` no longer exists. `ToolRunner::planned_edit` (`src/agent/tool_runner.cpp`) puts everything that isn't a cut under the key `captions`.
- **What goes wrong:** `level_clips` on three clips would answer `"captions": {"count": 3}`, and the model may tell the user about captions.
- **Suggested wording:** "`PlannedEdit` gets the name of its answer: `cut`, `captions`, or `loudness`. `level_clips` answers `loudness: {count, target_lufs}`; `set_loudness` answers `loudness: {before_lufs, target_lufs, volume_percent}`." Delete the sentence about `ToolRunner::cut`. The "if plan 21 is built" clauses can go too, since it is built.

## Status of the findings of round 1

| # | Finding | Status |
|---|---|---|
| 1 | Jump test can't pass | Resolved for each single effect. Left over: several echoes in one chain (M3). |
| 2 | `find_issues` times | Resolved; the formula is right, and a test is there |
| 3 | Echo of cut-out sound | Resolved. The fix brought in two edge cases (M2). |
| 4 | `compare.cpp`, three project views | Resolved; matches today's code |
| 5 | `level_clips` formula | Resolved; calling it twice changes nothing |
| 6 | Prompt contradiction | Resolved; the line and both descriptions are still there, as the plan says |
| 7 | Speed test measures the start | Resolved by measuring the middle, but the burst length is missing (M4) |
| 8 | Limiter test at low tones | Resolved (440 Hz named) |
| 9 | Effects change the loudness | Resolved by the note |
| 10 | Present tests to change | Resolved; all those named exist. I found no further test that expects silence. |
| 11 | `check_sound` | Resolved |
| 12 | Planned edits | Partly resolved: it points to plan 23, but the code moved on (M8) |
| 13 | Layers for the dialog | Resolved; `app` may include `agent` |
| 14 | "Read first" | Resolved |
| 15 | Order of steps | Resolved |
| 16 | Cost of starting | Resolved as a measurement to make |

## Calculations checked

The filter tests ran in small C++ programs against the **project's own FFmpeg libraries** (`build/app/vcpkg_installed`, LGPL), using a mono-in-both-channels copy of `SoundFilter` written from §4.2. Homebrew's ffmpeg 9.1 was used only for the peak level of a test file.

| Claim | Result |
|---|---|
| All chains accepted at least, usual and greatest values | 58 of 58 |
| `bass` 100 | +14.72 dB at 40 Hz, 0.00 at 1 kHz |
| `remove_hum` 80 | -33.6 dB at 50 Hz, -1.38 at 440 Hz |
| `telephone` | -19.1 dB at 100 Hz, -0.07 at 1 kHz |
| `reduce_noise`, delay of 1200 | burst moved 0 samples; also with two of them and 2400 |
| `pitch` 12 on 440 Hz | 880.0 Hz |
| One read against pieces of 1000 | identical for all chains tried |
| Jump to 5 s, steady tone | at most 0.00005 for every single effect, also `echo` at 1000 ms |
| Limiter below the limit | identical samples |
| Limiter, 440 Hz at 1.6 | greatest value 1.0, no equal neighbours |
| Present mixer tests against the limiter | `sound.m4a` peaks at -10 dB, so those tests stay below the limit |
| Time for 6 s of sound | 5 to 23 ms per effect |
| Ducking, simulated in 10 ms blocks | 0.25 at 1.12 s, rising from 2.5 s, 1 at 2.95 s |
| Key from 1.5 s earlier | enough: no difference in 20,000 random patterns |
| Loudness | 200; -16.99; 141; -26.02 |
| Half sound, half silence | -20.0 on hand-made windows; -20.06 with the real overlapping ones, which would be stored as -20.1 |

Also checked in the code: folder dependencies (all instructions respect `tests/layers_test.cpp`), `timeline_at` in `add_silences` and `add_sentences`, and that the mixer runs on its own thread, outside the real-time callback.

## What I did not check

- Whether the app builds or its tests pass with these changes. Nothing was built.
- The 50 ms limit for starting to play, and the 1.5 LU comparison with a real export.
- How anything sounds, including whether the early start of slow clips is noticeable.
- The QML layout in detail, and the evaluation cases with a model.
- Real channel differences: all test signals were the same on both sides. Pan and `channels` were only worked out by hand.
- The catalog's AFX, AUD and TIM numbers, and plan 29.
