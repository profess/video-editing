# Goldfish review of plan 27, round 1

**Reviewed:** working-tree file `plans/27-transitions-and-time.md`, git blob `58dba801e92a35f789ce83551fb4494a3ee336df`, on commit `a387558`, 2027-01-01. I am a fresh reader with no part in the discussion.
**Scope:** the whole plan, each part judged separately, against the code in the working tree (plans 21, 22 and 23 are built). Nothing was changed, built, tested or run. Statements about behaviour come from reading the code and from small calculations by hand.

## Verdict

| Part | Verdict | Blocking | Should fix | Minor |
|---|---|---|---|---|
| 1: transitions | **Changes needed**, narrowly. The design fits the code of plan 21. | 0 | 4 | 5 |
| 2: changing speed | **Changes needed.** The list of points is a sound idea, but some places that must change aren't named or contradict each other. | 2 | 9 | 5 |

All expected values in the tables of §4.4 and §4.9 are right (see "Checked and right").

## Comprehension

**Part 1**
- 17 new types for `transition_in`, with an optional angle, colour and curve. A table in `src/document/transition_kinds` says what each type has.
- Fourteen need both pictures at once. `scene_at` gives a `TransitionLayer`; the drawer puts both clips into work pictures, applies their effects, and `transition.frag` mixes them over the canvas.
- Three need no new shader code: `dip_to_color` is a coloured layer, `blur_dissolve` and `glitch_cut` add an effect of plan 21 to ordinary layers.
- The present transitions, their length and their place (centred on the cut) stay. `set_transition` gets three params.

**Part 2**
- `Retime` gets an optional list of points, "at this moment of the clip, this source time", with straight lines between. Ramp, reverse, freeze, boomerang and loop all make such lists.
- `properties.*` is the only place that reads the points. Splits and cuts work through `piece`. Operations that would need new source refuse.
- One operation, `retime_clip`, works the points out. Such clips are silent.
- Playing backwards is the risk: `VideoSource::want_before` decodes a range from a key frame and keeps it. It is measured before the operation is built; if 1080p60 fails, reversed clips wait for plan 29.

**Order:** part 1 before part 2 (proposal 4). Inside part 1: document and playback, drawing, window and agent. Inside part 2: points, measurement, operation, playing, window and agent. Neither part has a table of steps; I took the order from the sections and the sentence in §4.7.

## Blocking findings (both in part 2)

### B1. §4.7, §4.6: a clip that runs backwards begins with a picture that isn't part of it

- **Evidence:** `source_out_ms` is the end of the range, not its last picture. A clip 0-1000 at 60 fps shows the file's frames 0 to 59 (`source_frame`, `src/playback/scene.cpp:38`). With points (0, 1000), (1000, 0) and "the source time at the frame's time, then the nearest frame", the reversed clip shows frames **60**, 59, … 1. The limit is the file, not the clip.
- **What goes wrong:**
  - A clip that ends at a change of shot flashes one picture of the next shot when it is played backwards. The turning point of a boomerang does the same. Frame 0 is never shown.
  - "Freeze the last picture for 2 seconds" has the same problem: a freeze at the clip's end holds the picture after its last one. The plan also doesn't say whether `at_ms` may be the clip's end. The evaluation in §4.8 (2000 ms longer, last 2000 ms one source time) needs exactly that.
  - The test "each frame of a reversed clip is the exact one" can't be written, because the right frame isn't defined.
- **Fix:** add to §4.7: "Where the line goes down, the picture is the one before the nearest frame (59, 58, … 0 in the example). Where it stands still at `source_out_ms`, it is the clip's last picture." Add to §4.6: "`freeze` also allows the clip's start and end." Put the frame numbers of the example into §4.9. In transitions the line still goes on past the clip.

### B2. §4.5: trimming with the mouse and the keyboard isn't planned, and gives wrong lengths

- **Evidence:** the window turns a time on the timeline into a source time itself: `trim_to` in `src/timeline/drag.cpp:72` uses `length * speed_percent(clip) / 100`. Both drags and `trim_to_playhead` / `extend_to_playhead` (`src/timeline/quick_edits.cpp:135`, `:149`) call it. The plan doesn't name these files, and `src/timeline` isn't under "Read first". With points, `speed_percent` is 100.
- **What goes wrong** with the ramp 100 → 300 of §4.9 (lasts 500):
  - Drag the end to 250: `trim_clip` gets `source_out_ms` 250, and the clip ends at 183.
  - Drag the end *outwards* to 600: it gets 600, and the clip becomes *shorter* (352).
  - Drag the start without ripple: the right edge no longer stays in place.
- **Also:** `trim_clip` takes source times, and `timeline_at` gives the first moment of one. So an edge can't be put inside a freeze. Clips that run backwards, loop or go back and forth can't be trimmed at all, although `piece` can do it. A user who wants a reversed clip a little shorter must make it normal first, or split and delete.
- **Fix:** say how an edge of such a clip is trimmed: by timeline time through `piece`, for all lists of points. For example, `trim_clip` gets a second pair of params in timeline time, which `trim_to` uses for these clips; longer than now is refused with `time_map_fixed`. Say that the start stays where it is, as `trim_clip` promises. Add cases for a ramp, a freeze and a reversed clip, and `src/timeline` to "Read first".
- **Decision by the user:** may backwards and repeated clips simply not be trimmed in version 1, or must it work? I recommend that it works.

## Should fix, part 1

### S1. §4.4: `flash` contradicts the prompt and an evaluation

- **Evidence:** `src/agent/prompts/system_v4.md:42` says "A flash is one dip_to_white with 200 to 300 ms". `check_flash` in `evals/eval_footage.py:629` fails every other type. Now there is a type called `flash`.
- **What goes wrong:** the model sees two instructions for the same word. If it takes `flash`, the present evaluation H4 fails although the result is right.
- **Fix:** change the line to `flash` and let `check_flash` accept both types. Or keep the line and say in the table when `flash` isn't meant.

### S2. §4.3: with a missing or broken file the preview stays on an old picture

- **Evidence:** today `Preview::current` skips a layer whose file is missing or can't be opened (`src/engine/preview.cpp:130`, `:136`), and the other clip of a dissolve is still shown. `TransitionPicture` needs two `LayerPicture`s, and the plan says: "Until both pictures are there, `complete` is false". While that is so, the frame before stays on the screen (`src/engine/preview.hpp:43`).
- **What goes wrong:** if one of the two files was moved, its picture never comes. In a push the preview shows an old frame during the whole transition, or for ever if it is paused there.
- **Fix:** "A picture whose file is missing or broken counts as transparent and doesn't make the frame incomplete; its error is still noted." Make both pictures optional.

### S3. §4.3: opacity before the effects gives another picture than outside the transition

- **Evidence:** the plan says "exactly as plan 21 does …, but with its opacity; then its effects". The code draws with opacity 1, applies the effects, then the opacity (`block.more[0] = 1;  // the result gets the opacity` in `src/engine/drawing/frame_drawer.mm`; also in `src/engine/AGENTS.md`, "Effects").
- **What goes wrong:** `glow` adds light to multiplied colours. A white clip at 50 % opacity with glow 40 has the value 0.50 normally and 0.65 in the transition. It gets brighter when the transition begins and jumps back when it ends.
- **Fix:** draw with opacity 1, apply the effects, and give `transition.frag` both opacities to multiply with. Test: a clip at 50 % with `glow`, at p = 0, looks as it does without a transition.

### S4. §4.2, §4.4: places that list the types or settings aren't named

- **Evidence and effect:**
  - `describe_transition` (`src/operations/describe.cpp:138`) has a list of four names. An unknown one gives "**Removed** the transition of …", so "Added a push" appears as a removal in history and review.
  - `properties_view.cpp:105` gives the agent only type and length. It can't see angle, colour or curve, and because params left out return to their usual values, it would reset them unknowingly.
  - `evals/support/document.py:102` allows four types: each evaluation with a new one fails on reading the document.
  - `properties_of` in `src/app/editor/editor_session.cpp:125` gives the window no angle, colour or curve.
  - The message of `setting_not_available` is "This **effect** doesn’t have that setting."
  - `--measure-cuts` can only dissolve (`bool dissolve`, `src/app/playback_test/measure_project.hpp:21`), so the measurement with `whip` needs a new option.
- **Fix:** name these six places. `describe` should take its names from `transition_kinds()`.

## Should fix, part 2

### S5. §4.8, §4.9: keyframes don't work on clips that run backwards

- **Evidence:** `set_keyframes` takes timeline times in order and demands that the source times also increase (`src/operations/edits/set_keyframes.cpp:88`). `add_animations` in `src/operations/support/properties_view.cpp:27` shows only keyframes between the source time at the clip's start and at its end.
- **What goes wrong:**
  - On a reversed clip, two keyframes in one call are always refused with "Two keyframes are at the same time". A slow zoom isn't possible. Inside a freeze and across a boomerang it is the same.
  - The agent sees an empty list of keyframes for a reversed clip, and for a boomerang, whose start and end are the same source time.
  - Keyframes that are there already play with their curve reversed.
- **Fix:** say what should happen. The simplest rule: on clips with points that don't only run forwards, `set_keyframes` refuses with a rule and message of its own, and the view shows all keyframes in the source range. The better one for reversed clips: sort by source time, and mirror `ease_in` and `ease_out`.
- **Decision by the user,** because "play it backwards with a slow zoom" is an ordinary wish.

### S6. §4.5: cutting inside a freeze breaks the document's own rule

- **Evidence:** the rule says the least and greatest `source_ms` *are* `source_in_ms` and `source_out_ms`, at least 1 ms apart. `piece` says "if they are equal, one end is moved by 1 ms". It doesn't say that a point moves too.
- **What goes wrong:** the frozen clip of §4.9 cut from 450 to 850 has the points (0, 400), (400, 400). If only the source range becomes 400-401, the greatest point isn't `source_out_ms`, `validate_document` throws, and the split is refused as a bug.
- **Fix:** "…then the source range is made 1 ms longer within the file. For a list whose points all have the same source time, the rule is only that this time lies in the range." Add a case that cuts twice inside one freeze.

### S7. §4.6: "twice gives the clip as it was" isn't true for a clip with a constant speed

- **Evidence:** the plan only removes `retime` if the result is "the plain source range at 100 %". A clip at 200 % reversed twice has the points (0, in), (500, out).
- **What goes wrong:** it isn't the clip as before. The speed slider is gone, it counts as "changing", and `slip`, `join_clips` and `replace_clip` refuse it. With plan 25 it also stays silent, where it was heard before.
- **Fix:** "If the result is one straight line forwards over the whole range and its speed is a whole percent within the rule of `check_properties`, store it as `speed_percent`, or as nothing at 100." Add the case "200 %, reversed twice".

### S8. §4.5: four more places read `speed_percent == 100` as "normal"

- **Evidence:** with points, `speed_percent` is 100. Besides `map_to_timeline`, which is named:
  - `speech_on` in `src/agent/tools/caption_tools.cpp:206`: the window offers captions for a clip whose words `map_to_timeline` leaves out.
  - `goes_on` in `src/footage/edit_issues.cpp:49`: a ramp followed by normal material counts as one unbroken clip, so the check for cut words at the normal clip's edge is skipped.
  - `badge` in `src/app/editor/models.cpp:52`: no sign of the speed.
  - `check_properties` in `src/document/invariants.cpp:35`: "stores the usual speed" refuses **every** list of points.
- **Also:** §5 tells the implementer to look for places that *calculate* with the speed. These only compare.
- **Fix:** name them, and change §5 to "calculates or compares". With plan 25, `is_speed_heard(clip)` must be false for clips with points; then `speech_on` and `map_to_timeline` are right together.

### S9. §4.5: `roll_slip_slide` needs more than a refusal

- **Evidence:** "If plan 22 is built": it is. `resize` (`src/operations/edits/roll_slip_slide.cpp:98`) replaces `retime` by `{speed, length}`, and `move_start` / `move_end` set the source range from that. `limit_start` and `limit_end` work out the limits from the speed.
- **What goes wrong:** the plan refuses only when such a clip would get longer. If it gets shorter, the code above drops its points and stores the speed 100, which `validate_document` refuses as a bug.
- **Fix:** "For a clip with points, `move_start` and `move_end` use `piece`, and the limit is its present length." Add one case for a roll and one for a slide that shorten it.

### S10. §4.7: what must change for decoding backwards isn't complete

- **Evidence and effect:**
  - `SourcePool::get` uses `max_pictures` only when it opens a clip's file (`src/engine/video/source_pool.cpp:39`). Reverse a 4K clip that is on the screen: its store keeps the old limit of 12, not 40.
  - `pictures_for` already gives 48 at 1080p. "40 instead of `pictures_for`" makes that smaller.
  - `prepare_upcoming` (`src/engine/preview.cpp:95`) asks forwards from the first picture. For a reversed clip it loads pictures that are never shown, and the clip begins late.
  - `kAheadUs` times the speed is 0 in a freeze. Then nothing is prepared for what comes after it, and the store drops pictures by another rule (`trim(…, ahead_us_ > 0)`).
  - Export keeps 16 pictures (`src/export/export_video.cpp:27`). The plan doesn't say how large its `behind_us` is; 300 ms at 60 fps doesn't fit.
- **Fix:** "`max(pictures_for, 40)`; the pool opens the clip again, or passes the new limit on, when the number changes. `prepare_upcoming` uses `want_before` for such clips. In a freeze, look ahead at the speed that follows. Export asks for as many pictures as its store holds." 40 pictures of 4K are 500 MB at 8 bits and 1 GB at 10 bits, for each such clip: write that down.

### S11. §4.6, §4.7: loops jump back, and nothing prepares the jump

- **Evidence:** the pool has one decoder per clip id. At the end of a round the next picture is at the start of the range: a seek, and decoding from a key frame. `want(us, ahead)` only looks forwards from now.
- **What goes wrong:**
  - Each round begins with old pictures until the seek is done. No measurement covers that; the bar in §4.7 is only for backwards.
  - The jump lasts 1 ms. `source_ms_at` works with exact fractions today. At 60 fps about 4 % of all clip lengths put a frame inside that millisecond, which then shows a picture from the middle of the clip for one frame.
- **Fix:** for the second: "the frame's time is rounded to whole ms before the points are asked". For the first: keep the first pictures of the range in the store for as long as the clip loops, or accept the nearest picture, and say which. Measure a loop together with the reversed clip.

### S12. §4.6: a ramp can give points at the same moment, or no length

- **Evidence:** 16 steps for each pair of moments, rounded to ms, while `at_ms` must strictly increase. The source from 0 to 20 from 100 to 300 % lasts 10 ms; its steps are 0, 1, 1, 2, 2, 3, ….
- **Also:** "only on clips without points or that run forwards" doesn't say whether a freeze runs forwards. Inside one `s1 = s0`, so the part has length 0 and the freeze disappears.
- **What goes wrong:** an `InvariantViolation` for two moments close together, which the agent makes easily.
- **Fix:** "as many equal steps as fit at 1 ms or more, at most 16; points at the same ms are left out" and "a clip with a part that stands still doesn't count as running forwards". Say also that a result under one frame is `too_short`.

### S13. §4.7: the order of shots, and a second place that turns them around

- **Evidence:** the plan swaps the ends in `map_to_timeline`. But shots are added in the order of the source, and `split_at_shots` (`src/agent/tools/bulk_cuts.cpp:157`) expects them in order of time. For a reversed clip the first one is the latest, so all others are left out. `shown_parts` (`src/footage/search.cpp:92`) converts on its own and gives the agent a range whose start is after its end.
- **Fix:** sort the shots of each clip by start, and use one helper in `properties.*` for "the timeline range of a source range" in both places. Test `split_at_shots` on a reversed clip.

## Minor findings

**Part 1**

- **M1. §4.3, shader:** `new_pipeline` loads `<name>.vert` and `<name>.frag` of one name (`frame_drawer.mm`), and `effect.vert` declares the whole block of `effect.frag`. Give `transition` a `.vert` of its own, or a block with the same layout. Name `CMakeLists.txt:195`, where shaders are listed.
- **M2. §4.1, `noise_wipe`:** "stretched to 0..1" has no numbers. Write `clamp((n − a) / (b − a), 0, 1)` with a and b. Without the limit, "every kind at p = 0 and 1" can fail.
- **M3. §4.4, window:** there are three groups (Fades, Wipes, Movements), but the table has no field for it, and it isn't said where `flash`, `film_dissolve`, `blur_dissolve` and `glitch_cut` belong. Add `group` to `TransitionKind`.
- **M4. §4.2, curve:** say that `dissolve` and the dips get `easing` too, and that `crossfade` doesn't: nothing in `audio_plan` reads it. With a curve the middle of a dip or of `glitch_cut` isn't at half of its frames, so `first_frame` opens the next clip at another moment. That only costs a little time; a sentence is enough.
- **M5. §4.4, drawing test:** "every kind … directly with a `TransitionPicture`" can only mean the 14 with shader code. Test the other three as scene layers. The tests that use `SolidLayer{.white = …}` (`tests/drawing_test.cpp:538`, `tests/playback_test.cpp:79`) change with the colour, and so does `solid_part`, which keeps exactly two.

**Part 2**

- **M6. §4.7, measurement:** `scripts/make_playback_clips.sh` has no 1080p60 clip, and the distance between key frames isn't given. It decides the result: a step of 20 pictures needs about 40 decoded pictures with a key frame each second, and about 135 with one every 250 pictures. Name the clip and its distance, and measure a long one too. `Player` keeps 64 pictures; measure with 40.
- **M7. §4.5, old versions:** an older app doesn't just play the clip at normal speed. It reads a `retime` with the speed 100, and then refuses every edit ("stores the usual speed"), since `validate_document` runs after each operation. Correct the sentence; the decision can stay.
- **M8. §4.6, limits:** `hold_ms` has no least and greatest value. The window's "Repeat" doesn't say how often. Say which menu entries are off on which clips; `retime_clip` takes one clip, but several can be selected.
- **M9. §4.8, places for a new operation:** `describe.cpp` (a sentence and plain messages for `time_map_fixed`, `speed_not_possible`, `too_many_points`; `outside_clip` now says "…to split it"), the counts of tools in `tests/operations_test.cpp:172` and `tests/agent_test.cpp:212`, and `Retime` in `evals/support/document.py`. In `system_v4.md`, the formula for the source position and "To shorten or cut a clip whose speed isn't 100 …" must also cover a changing speed.
- **M10. Out of date or dependent on other plans:** "if plan 22 is built" and "of part 1 once plan 21 is built" can go. "Not with stills" means nothing until plan 24 is built: say that whoever comes second adds it. The file also needs a table of steps for part 2, because the measurement comes before the operation.

## Checked and right

- **Colours and places (§4.4):** `film_dissolve` gives 171.9, 100.1, 100.1 and a dissolve 166, 89.5, 89.5. `wipe`, `clock_wipe`, `iris`, `barn_doors`, `push` and `slide` have the expected colours at the given pixels. The rule for wipes gives exactly 0 and 1 at the ends. 17 types, 14 with shader code. The samples of `whip` never leave the two pictures.
- **Times (§4.9):** all nine rows, including 375, 167, 2001 and 500, and the points of both halves of the split.
- **`fit`:** where the speed is rounded, the length asked for can lie outside the present rule (60 000 ms in 33 000: 182 % gives 32 967), as the plan says.
- **Code:** `value_at`, `effect.vert`, the work pictures, both places that fill a `LayerPicture`, `setting_not_available`, `value_out_of_range`, `overlap`, `ripple_blocked` and the list written out in `ClipProperties.qml` are as described. A work picture returned by `apply` stays taken until the next frame. Dissolves of 4K60 clips dropped 0 of 737 pictures ([results](../results/10-m3.md)), so the bar for `whip` is reasonable.

## Readiness

| Part | Step | Could I start now? | Findings |
|---|---|---|---|
| 1 | Document, playback, operation (§4.1, §4.2) | Yes | S4, M2, M4 |
| 1 | Drawing, preview, export (§4.3) | Yes, after S2 and S3 | S2, S3, M1, M5 |
| 1 | Window, agent, evaluations, measurement (§4.4) | After S1 | S1, S4, M3 |
| 2 | Points in the document (§4.5) | No | B2, S6, S8, S9 |
| 2 | Measurement of playing backwards (§4.7) | Nearly: the clip and its key frames must be named | M6 |
| 2 | `retime_clip` (§4.6) | No | B1, S7, S12 |
| 2 | Playing and exporting (§4.7) | No | B1, S10, S11, S13 |
| 2 | Window and agent (§4.8) | No | B2, S5, M8, M9 |

## The proposals of §6

| # | Clear enough to decide? | What depends on it |
|---|---|---|
| 1 Clips with a changing speed are silent | Yes. Since plan 25 was confirmed, the user should know the contrast: a clip at a constant 200 % will be heard, but a ramp to 200 % and a boomerang won't. | `is_silent`, words and silences, captions, the prompt. Heard ramps would be a plan of their own. |
| 2 A transition stays centred on the cut | Yes | `transition_window`, `longest_transition`. TRN-6 stays partly open. |
| 3 These 17 transitions, one length (500 ms) | Yes. Two kinds of white flash, `dip_to_white` and `flash`, need a word (S1). The prompt's 300 to 400 ms for push and whip is advice to the agent; the usual value stays 500. | The table, the shader, the prompt |
| 4 Part 1 before part 2 | Yes. The parts share `scene.cpp`, `preview.cpp` and `export_video.cpp`, but don't need each other. | Only the order |

**Further decisions for the user:** whether clips that run backwards or repeat can be trimmed (B2), and whether they can have keyframes (S5).
