# Goldfish review of plan 25, round 3

**Reviewed:** working-tree file `plans/25-sound.md`, git blob `f3c7597f2c4eb9f36bf2fa512f433111e3942bbd`, on commit `094230e`, 2027-01-01. I am a fresh reader with no part in the discussion.

**Scope:** the passages changed after round 2: §4.1 (numbers, amount 0), §4.2 (`run_in`, what may be heard again, accuracy of `atempo`), §4.3 (`AudioPlan`, speed, words), §4.4 (`copy_properties`), §4.6 (windows, answers), §4.9. I read the rest for understanding only. My findings were fixed before I opened the round 2 report. Nothing in the repository was changed or built, and none of its tests were run.

**Status of the findings:** all are worked into the plan. The same reviewer checked that in a follow-up (git blob `76e3c0b7a63ab9eafd3188facd97738577c2af35`, 2027-01-01): passed.

## Verdict: changes needed (narrowly)

All findings of round 2 are worked in, and nearly all are right. Two of the changed passages would still give wrong behaviour if followed as written:

- **B1:** a decimal point doesn't help when the system language writes a comma. FFmpeg then refuses the point, and the planned test doesn't notice.
- **B2:** `bool continues` looks back over only one clip, so a word that was cut out can still echo.

Each fix is one or two sentences, and neither needs a question to the user. Once they are in, the plan can be implemented. Checking those two sentences is enough; another full round isn't needed.

| Step | Could I start now? | Questions I would have to ask | Findings |
|---|---|---|---|
| 1 `SoundFilter`, limiter, speed | Yes, after B1 and B2 | none | B1, B2, M1, M2 |
| 2 Effects, pan, channels | Yes, after B1 (same place in the code) | none | B1 |
| 3 Track volume, pan, ducking | Yes | none | none |
| 4 Loudness tools, agent | Yes | none | M3 |
| 5 Window, documents | Yes | none | none |

## Comprehension of the changed parts

- **Numbers (§4.1):** each number in a chain is built from whole numbers: sign, whole part, point, 6 digits. Nothing that follows the system language is used. An amount of 0 is allowed but makes no chain, so the chain tests use 1 instead.
- **Run-in (§4.2):** after a jump the filter starts earlier by half a second, plus `2t` per echo, plus 97 ms per room. What comes out before the wanted place is thrown away, plus the filter's delay.
- **Cut-out sound (§4.2):** with an echo or room, the source is silent before the entry's first source sample, which with a crossfade lies before the in point. It is not silent if the clip before is a heard, unbroken continuation.
- **Speed (§4.2, §4.3):** `atempo` comes first in the chain. Sounds can begin a little early, which is accepted. `is_speed_heard` (25 to 400 %) is one rule, used by `is_silent`, `map_to_timeline` and `speech_on`. `find_cut_words` converts the word's times itself and doesn't limit them to the clip.
- **Plan (§4.3):** the new fields of the audio plan have neutral values, so the present mixer tests stay valid.
- **`copy_properties` (§4.4):** the part `sound` also takes effects, pan and channels, on both kinds of tracks, and never fails because a file has no sound.
- **Loudness (§4.6):** window `i` covers `i · 100 ± 200` ms. Only windows wholly inside the range count; if there are none, the one nearest to its middle. The two tools answer under `loudness` instead of `captions`.

## Blocking findings

### B1. §4.1 and §4.9: with a decimal comma in the system language, FFmpeg refuses the point

*Found before reading round 2.*

- **Evidence in the plan:** line 84 says numbers are written with a point, "because a decimal comma would end the filter". The test at line 202 expects "still a point".
- **Evidence in FFmpeg:** it reads the numbers of most filters with the C function `strtod` (`libavutil/eval.c:117` in the project's FFmpeg source), which follows the process's language. `aecho` is an exception; it has a reader of its own.
- **Evidence in the app:** `QGuiApplication` (`src/app/main.cpp:78`) switches the process to the language in `LANG`. I checked with Qt 6.10.3: under `LANG=de_DE.UTF-8` the decimal sign is a comma. Nothing in `src/` sets it back.
- **Measured** with the project's FFmpeg and the language `de_DE.UTF-8`:

| Chain | Result |
|---|---|
| `atempo=2.000000`, `atempo=1.250000` | refused, "Invalid argument" |
| `bass=g=15.000000:f=120`, `highpass=f=80.000000` | refused |
| `highpass=f=80` | accepted |
| `aecho=1:1:250.000000\|500.000000:0.180000\|0.090000` | accepted |
| `atempo=1.250000` while the thread uses the "C" number format | accepted |

- **What goes wrong:**
  - The app is started from a Terminal with a German `LANG`. Every clip with a speed is silent, and so is every clip with an effect other than echo or room. The export stops with an error that names the file.
  - The planned test passes all the same, because it looks only at the text of the chain.
  - Started from the Finder, `LANG` is normally not set. Qt then keeps the point, and nothing goes wrong.
- **Suggested wording (§4.1):** "FFmpeg also *reads* numbers in the process's language, and Qt sets that from `LANG`. So `SoundFilter` builds its graph while its thread uses the number format of the "C" locale (`newlocale(LC_NUMERIC_MASK, "C", …)` and `uselocale`, put back afterwards)."
- **Suggested test (§4.9):** "with the system language `de_DE`, `bass` at 30 and a speed of 125 % | the chain has a point, **and `SoundFilter` builds it and gives sound**".

### B2. §4.2: `continues` looks back only one clip, so a cut-out word can still echo

*Found before reading round 2.*

- **Evidence:** line 117 promises "Nothing that was cut out may be heard again". Its exception checks only "the clip before it on the track". If that one passes, "the source goes on before it" without a limit. An echo reaches back up to 2 s, and several echoes in one chain reach further.
- **Example:**
  - The file has a filler word at 1.90 s, which was cut out.
  - Clip B shows 2.0 to 2.2 s. Clip C goes on from 2.2 s, after a split. Both are heard.
  - C has an echo of 400 ms.
  - B passes every condition, so C's source is open to the whole file, including the filler.
- **Measured** with the chain at the usual amount and a word at 0.5:

| Source open from | Loudest sample in C |
|---|---|
| the whole file (`continues`) | 0.090, 105 ms after C begins |
| 2.0 s, where B begins | 0 |

- The same happens if the piece before B was split out and *muted*. That is the case the new condition was meant to solve.
- **Suggested wording:** "Exception: … the source goes on before it, back to the start of the unbroken row of such clips, and is silent before that. `AudioPlanEntry` gets `std::int64_t source_from_sample` for this: where that row begins in the file, or `source_start_sample` if nothing continues into the clip." This replaces `bool continues`.
- **Suggested test:** "three clips from two splits, the first muted, the second 200 ms long, the third with an echo of 400 ms | a burst in the first isn't heard in the third".

## Minor findings

### M1. §4.2: the early start also lets a cut-out word in at the end of a clip

*Found before reading round 2.*

- **Evidence:** line 119 accepts that sounds begin early. It doesn't say that this also applies to sound right *after* the out point, and line 117 promises the opposite.
- **Measured:** a word that begins exactly at the out point is heard at full level before the clip ends:

| Speed | Heard before the end, up to |
|---|---|
| 25 % | 137 ms |
| 50 % | 53 ms |
| 75 % | 31 ms |
| 125 to 400 % | 17 ms |

- **What goes wrong:** a filler word is cut right behind a clip at 50 %, and its first 50 ms can still be heard as a blip.
- **Suggested wording:** add to "Accepted": "For the same reason up to 53 ms (50 %) or 137 ms (25 %) of a word that begins right after the out point can be heard at the end of the clip." And in §4.9, "By ear": "a word cut off right behind a slow clip".

### M2. §4.3: "the half second of running in" is out of date

*Found before reading round 2.*

- **Evidence:** line 130 still says half a second. By §4.2 it is now 2.5 s for one echo of 1000 ms, and 16.5 s for eight.
- **Measured** with the app's `SoundReader` on an AAC file, five clips starting together: 15 ms at 0.5 s, 20 ms at 2.5 s, 30 ms at 4.5 s, 87 ms at 16.5 s.
- **What goes wrong:** the limit of 50 ms holds for real use. A measurement with short effects wouldn't show what a long echo costs.
- **Suggested wording:** "so the running in (§4.2) is spent there: measure … with five clips that have effects, one of them an `echo` at 1000 ms, …".

### M3. §4.6: `count` must stay 0 for captions

*Found before reading round 2.*

- **Evidence:** "It has no `count`, so that becomes optional" (line 174). Today it is `count = 0` (`src/agent/tools/planned_edits.hpp:23`). `make_captions` returns without setting it when there are no words, and a present test expects `"count": 0` (`tests/agent_test.cpp:1285`).
- **What goes wrong:** with an optional that starts empty, that answer loses its `count`. The present test catches it, so this only saves a detour.
- **Suggested wording:** "it becomes optional, still 0 unless set otherwise, and `set_loudness` leaves it empty".

### M4. §4.2: a missing word

"comes from the same file ends where this one begins" (line 117) should be "comes from the same file, ends there where this one begins". The meaning is clear from "(a split)".

### Outside the scope, doesn't block

`aecho` cuts off at ±1 inside the chain, before the limiter. A 440 Hz tone at 0.9 through an echo with usual values had 728 flat neighbours in 4,800 samples. So a loud voice with an echo can still crackle, although §1 says the *sum* never does. One sentence in §4.1 that accepts this is enough, or lower the input with the second number of `aecho`.

## Status of the findings of round 2

| # | Finding | Status |
|---|---|---|
| B1 | `speech_on` treats clips with a speed as silent | Resolved. The rule is one function in `document`, which `agent` and `footage` may include. `caption_tools.cpp:206` and `footage.cpp:135` are the only two places besides `is_silent`. |
| B2 | `copy_properties` | Resolved. Both kinds of tracks already accept the part `sound`, and "Paste properties" always sends it (`quick_edits.cpp`), so the window does need nothing more. |
| M1 | `std::format` | Resolved for writing. The fix is only half of it: reading has the same problem (my B1). |
| M2 | Crossfade, muted piece | Crossfade resolved. The muted piece is resolved only if it is the clip directly before (my B2). |
| M3 | `run_in` for several echoes | Resolved; measured below. It left one outdated sentence (my M2). |
| M4 | Accuracy of `atempo`, length of the burst | Resolved. My numbers agree with the plan's. |
| M5 | Which windows count | Resolved and right |
| M6 | Amount 0 | Resolved; table and test now agree |
| M7 | Neutral values in `AudioPlan` | Resolved. The mixer tests list an entry's first fields by position, so the new fields belong at the end. |
| M8 | Answers of the loudness tools | Resolved; fits `ToolRunner::planned_edit`. One detail in my M3. |

The open point of round 2, the unconfirmed proposals, is settled: §6 records the user's confirmation.

## Calculations checked

Small C++ programs used the **project's own FFmpeg libraries** (`build/app/vcpkg_installed/arm64-osx-13`) with a copy of `SoundFilter` written from §4.2. Homebrew's `ffmpeg` was used only for the loudness example and to make one AAC file.

**`run_in`: a jump to 5 s against playing from 0,** steady tones of 50 and 440 Hz at 0.1 and 0.5, over one second. The limit is 0.001.

| Chain | Largest difference |
|---|---|
| `echo` 1000 ms, amounts 30 and 100 | 0.000000 |
| the same with the old half second, as a cross-check | 0.135 |
| `echo` 1000 ms twice | 0.000000 |
| `echo` 1000 ms and 250 ms | 0.000000 |
| `echo` with `room`; `room` alone | 0.000000 |
| `echo` with `compress` at 40 and 100, in both orders | 0.000000 |
| `compress` alone, twice and four times; `gate`, also with `echo` | 0.000000 |
| `remove_hum`, `high_pass` at 20 Hz | 0.00007 at most |
| `deess`, limiter | 0.000000 |

**Others:**

| Claim | Result |
|---|---|
| Chains with 6 digits are accepted at least, usual and greatest values | yes for all tried: noise, "s", compressor, gate, echo, room and pitch, plus single values of bass, treble and high cut |
| `bass` 100 | +14.72 dB at 40 Hz, 0.00 at 1 kHz |
| `telephone` | -19.14 dB at 100 Hz, -0.07 at 1 kHz |
| `remove_hum` 80 | -33.6 dB at 50 Hz, -1.38 at 440 Hz |
| `reduce_noise`, delay of 1200 | the burst's middle moved 0 samples |
| Short sounds begin up to 60 ms (50 %) and 150 ms (25 %) early | 55 and 145 ms |
| Middle of a 50 ms burst: 24 and 57 ms early | 21 and 54 ms |
| Middle of a 20 ms burst: 39 and 95 ms early | 37 and 91 ms |
| Burst at 2.0 s, at 200 % and 50 % | 0.995 to 1.005 s and 3.980 to 4.030 s. At 50 % this sits at the limit if the burst *begins* at 2.0 s, so centre it there. |
| Jump against playing, middle of the burst, limit 30 ms | 12 ms at most (400 %) |
| Limiter, 440 Hz at 1.6 | greatest value 1.0, no equal neighbours |
| Window `i` is `i · 100 ± 200` ms | right, by `loudness.cpp` and by measurement |
| Passage 16 LU quieter from 3 to 6 s | `loudness_of` gives exactly the passage's value, so -26.0 for the plan's example |
| Loudness values | 200; -16.99; 141; -26.02 |
| Cut word at 200 %, clip at 0 s, source 4000 to 5300 ms, word 5060 to 5460 ms | 530 to 730 ms, rightly reaching past the clip's end at 650 ms |
| Ducking times | 112.5 ms down; 1 again at 2.95 s |

**Code places:** I searched `src/` for everything that treats a clip with a speed as silent or handles its sound fields by name. Besides the places the plan names, I found none that needs a change. `join_clips` compares whole clips as JSON, and the waveform already converts times and takes its colour from `is_silent`. The instructions in scope respect `tests/layers_test.cpp`. The present tests named in §4.9 exist and are all that expect silence.

## What I did not check

- Whether the app builds or its tests pass with these changes.
- The start time of the finished mixer, including the ducking key over twenty short clips.
- The 1.5 LU comparison with a real export.
- How anything sounds.
- Real differences between left and right: all test signals were the same on both sides.
- The catalog's numbers, the window in detail, and the evaluation cases with a model.
- Other files in the working tree, among them some in `src/agent`, changed while I was reading. The plan itself didn't. Line numbers are those at the end of my review.
