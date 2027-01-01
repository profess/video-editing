# Goldfish review of plan 28, round 1

**Reviewed:** working-tree file `plans/28-masks-and-tracking.md`, git blob `93d4d51f341a4666aa7a14474632dea9d5c8cb20`, on commit `a387558`, 2027-01-01. I am a fresh reader with no part in the discussion.
**Scope:** the whole master plan, each part on its own; §4.0 against the code; the fit with plan 29 (blob `ff1fb6ae5adedd56aacb30e55063512398f333e2`, not built, not reviewed here) and with plans 24 and 26 where this plan uses them. I read the code but changed, built and tested nothing. Claims about Apple's Vision (speed, quality) are not checked.

## Verdict

| Part | Verdict | Could I start now? | Findings |
|---|---|---|---|
| 1 Masks | **Changes needed** | After B1; S1 to S7 should go in first | B1, S1 to S7, M1 to M3 |
| 2 Moving effects and looks | **Changes needed** | After B1 and B2 | B1, B2, S1, S2, S5, S7, M4, M5 |
| 3 Green screen | **Passed** | Yes | M6, M7 |
| 4 Faces | **Changes needed** | No: B3 needs a rule, B4 a decision by the user | B3, B4, B5 (stabilising), S2, S8 to S11, M8 |
| 5 Cut out the person | **Changes needed** | No: needs a spec of its own, after plan 29 is settled | B5, S7, M9 |

The design is sound: one kind of mask, measured in the file's picture, which tracking only fills in. Nearly all gaps are places in today's code that the plan doesn't name, because plans 21 to 23 were built after parts of it were written.

**§4.0 matches the code.** All names exist as written: `Clip.effects`, `effects.*`, `set_effects`, `EffectChain`, `effect.frag` with `picture` and `before`, `LayerPicture.effects` and `source_ms`, `ClipEffects.qml`. Both places that fill a `LayerPicture` are still the only ones for projects (`src/engine/preview.cpp:146`, `src/export/export_video.cpp:37`). Two small differences are in M1. What §4.0 leaves out is *how* `ClipEffects.qml` saves, which is B1.

## Comprehension

- **What it does:** a clip can be cropped to up to 8 rectangles or ellipses with soft edges. An effect can be limited to such areas, or to everything outside them. Effect amounts, rotation and colours can change over time. A green or dark background becomes transparent. Faces are found, blurred and followed. A person is separated from the background.
- **Main decisions:**
  - Areas are in thousandths of the file's upright picture, at source times. So they stay on their subject when the clip is moved, scaled or split.
  - An area has a list of places over time. Width 0 means "not there" until the next place.
  - The clip's own mask comes first, then the effects, so a glow shines past a cropped edge. An effect's mask mixes the picture from before the effect with the one after it.
  - Green screen is two more rows in the table of effects.
  - Faces are a layer of the footage index. The agent's tools turn them into ordinary `set_effects`, `set_mask` and `set_keyframes`, which the user can see and undo.
  - Persons are a second, grey video, made in the background by the mechanism of plan 29.
- **Order:** masks, moving effects, green screen, faces, persons. 1, 2 and 3 need only plan 21. 4 needs 1. 5 needs 1 and the first step of plan 29.

**Recalculated, all correct:** the ten drawing cases of §4.1 (feather: 135.5 at x 16, 0 at 7, 255 at 24), `overshoot` 1.0877 and `bounce` 0.7656 at 0.5, all eight colours of the table in §4.3, `w` = 3412.8 and x = -63 in §4.4, about 20 s for 10 minutes of faces, about 40 s for a minute of persons.

## Blocking findings

### B1. §4.1, §4.2: every change in the effects panel deletes masks and keyframes

- **Parts:** 1 and 2.
- **Evidence:** with one clip selected, `ClipEffects.qml` builds the list anew from type, `enabled` and the four settings (`src/app/qml/panels/ClipEffects.qml:20-31`) and sends it with mode `replace` (lines 38, 44, 56, 66). `set_effects` with `replace` clears the list first (`src/operations/edits/set_effects.cpp`, `changed`). The plan only says what `add` keeps.
- **What goes wrong:** the user limits a blur to a face, then moves the slider of another effect, or changes the order. The mask is gone and the whole picture is blurred. Keyframes of the amount go the same way. The panel also always sends `amount_percent`, so under §4.2 even `add` ("removes them otherwise") deletes the keyframes when only the size is changed, or when the effect is switched off. The agent loses both when it reorders with `replace`.
- **Fix:** say how each change in the panel keeps them. For example: the entries of `effects_for_window` carry `mask` and `amount_keyframes` unchanged, `current()` passes them on, and an animated amount is left out of the entry. Or: `replace` takes them over from the clip's n-th effect of the same type. Add a test in `tests/window_test.cpp`: move a slider, reorder, switch off and on; mask and keyframes are still there.

### B2. §4.2: the places that know the names of animated properties aren't named

- **Part:** 2.
- **Evidence:** the plan lists `limits_of`, `can_animate`, `placement_of` and `look_of`, and says "Copying clips needs nothing". These also have to change:

| Place | What happens if it is forgotten |
|---|---|
| `clear_constant`, `src/operations/support/common.cpp:102` | does nothing for the new names: value and keyframes both stay, which D-033 forbids |
| `has_constant`, `src/document/invariants.cpp:82` | everything unknown counts as `volume_percent`: the guard misses the case above, and **refuses** keyframes for rotation on a clip with a volume of its own |
| `set_clip_properties.cpp:216` to 221 | rotation and colours use the `apply` without animation: setting a constant doesn't end the animation |
| `copy_part`, `copy_properties.cpp:58` and 63 to 66 | rotation and colours are copied without `copy_constant`: again both at once |
| `add_animations`, `src/app/editor/editor_session.cpp:161-171` | `names.at(property)` throws `std::out_of_range`: selecting a clip with animated rotation, for example after an edit by the agent, ends in an uncaught exception |
| `shift_keyframes`, `common.cpp:110` (used by slip and `replace_clip`) and `copy_part` for `effects`, `copy_properties.cpp:69` | `amount_keyframes` stay at the old source times: after a slip the blur comes at the wrong moment, and pasted effects do nothing or the wrong thing |
| the connection to `playheadChanged`, `editor_session.cpp` near line 217 | it only looks at `clip->animations`, so the slider of an animated amount doesn't follow the playhead |

- **Fix:** put this list into §4.2 and delete "Copying clips needs nothing" (it is true only for `copy_items`, split and trim). Better still, one table of the animated properties with their field, so that the next one is a single row. Add cases: rotation keyframes on a clip with `rotation_degrees` 10 and volume 50; then a constant; slip, `replace_clip` and `copy_properties` with an animated amount.

### B3. §4.4: `follow_face` stops at the first cut, and what happens without a face isn't said

- **Part:** 4.
- **Evidence:** "At a shot boundary all faces end", so a person has a new id after each cut. `follow_face` follows one `face`, by default "longest × largest". But "A jump over a shot boundary: `hold` before it" assumes that the following goes on after a cut. Nothing is said for times at which the followed face isn't there.
- **What goes wrong:** the main use is "make this vertical and follow the speaker" on a clip with several shots, such as an edited interview. Taken literally, the picture stays where the first face was last, and the speaker of the next shot can be outside.
- **Fix:** choose per shot: in each shot of the clip, the face with the largest length × size; `face` overrides this for its own shot. Where there is no face: keep the last place to the end of the shot; a shot without any face gets x = y = 0. `hold` before every shot boundary. The mean over ±750 ms uses only boxes of the same face. Add a test with two shots with the face at 0.3 and 0.7, and one with a shot without a face.

### B4. §4.1, §4.4: a blurred face is seen again when the clip shows more of its file

- **Part:** 4. **Needs a decision by the user.**
- **Evidence:** `set_mask` refuses times outside the clip (`outside_clip`), so `blur_faces` can only store places within the clip's present range. What happens at the clip's two edges isn't said either (a face is usually there before and after). A mask has source times, so a later roll, slip or longer edge shows parts of the file for which there are no places.
- **What goes wrong:** the user blurs all faces, then pulls the clip 2 s longer or slips it. Before the first and after the last place "the same as there" holds: the blur stays where the face was, or the face is visible if the last place has width 0. Nothing says so, although §5 names a missed face as the first risk. `replace_clip` shows another file under the old places.
- **Options:** (a) `blur_faces` stores the places for the whole file, or for some seconds more on both sides, which needs a way past `outside_clip` for planned edits; (b) places only for the clip, and the window and `find_issues` warn when a clip with moving areas shows source times outside of them; (c) accept it and say it in the tool's answer. I would take (a) for trims and (b) for `replace_clip`. In any case write down that a face that goes on past the clip's edge gets a place exactly at that edge, worked out between its neighbours.

### B5. §4.5: part 5 doesn't fit plan 29 as that is written

- **Part:** 5. **The second point needs a decision by the user.**
- **No third kind of made file.** Plan 29 has `enum class MadeKind { picture, sound }`, `MadeFiles { picture, sound }`, and `recipe_of` which reads only `Clip.processing` (its §4.1, §4.3). Its pictures are HEVC at the original's size. A `person` file is next to the made picture, not instead of it; its recipe comes from masks on the clip or on an effect; and it is H.264, 512 × 384, grey. None of this is in either plan.
- **Stabilising moves the picture.** Plan 29 §4.6 shifts, turns and enlarges the picture by up to 25 % into a new file. Masks, face boxes and the person's outline are measured in the original. On a clip with both, a face's blur or the cut-out of a person lies beside its subject. This concerns part 4 too, as soon as plan 29 is built.
- **"The mask shows everything"** until the file is ready is unclear for an effect with an inverted mask: for "blur the background" it could mean a sharp or a fully blurred picture.
- **Fix:** give part 5 its own spec after plan 29 has passed its review: a third `MadeKind`, where its recipe comes from, its format, which file it is made from (the made picture if there is one), and "until it is ready, an effect with a `person` area isn't drawn, and a clip mask cuts nothing". For stabilising decide: refuse the combination with a clear message, or convert places with the stored camera path. Write it into whichever of plans 28 (part 4) and 29 is built second.

## Should fix

### S1. §4.1: the model sees the stored form in `set_effects`, and a forgotten `mask` removes the mask

- **Part 1 (and 2).** `SetEffectsParams` takes `std::vector<Effect>` itself. With `Effect.mask` and `amount_keyframes` in the struct, the tool's schema gets them too: nested lists, thousandths and source times, sent with every request, while the prompt asks for timeline times and percent.
- In `set_mask`, `mask` is "as above, or `null` to remove". `check_params` gives an optional field that is missing the value `null` (`src/operations/support/params.cpp:91`), so the two can't be told apart. A call without `mask` silently deletes the mask.
- **Fix:** `set_effects` gets a params struct with today's six fields; the window's way from B1 must fit this. `set_mask` gets `remove: true`, or a `mode`, and a missing `mask` is `params_invalid`.

### S2. §4.1, §4.2, §4.4: an effect is named by its type, but a clip can have a type twice

- **Parts 1, 2, 4.** `replace` allows one type twice, and the panel's "Add effect" makes it in one click. `set_mask` and `set_keyframes` take "a type". "Only here" on the second blur would change the first one.
- `blur_faces` uses `set_effects`, and `add` takes the place of an existing `blur`. A clip that is blurred as a whole becomes sharp except for its faces; an existing blur of a logo loses its mask or its amount.
- **Fix:** an optional number next to the type (`effect_index`, its place in the clip's list), which the window always sends; without it and with two of the type: an error that lists them. For `blur_faces` say what it does if the clip has the effect already: add a second one with `replace`, and replace only one whose mask it made itself, or refuse with a note.

### S3. §4.1: "no mask" and "no area is there now" look the same in the shader

- **Part 1.** The block has only `count`, and §5 says "without a mask it is skipped". When every area has width 0 (no face at this moment), `count` is 0. Read literally, the effect then covers the whole picture, or the cropped clip is shown whole.
- **Fix:** a flag of its own for "has a mask". With a mask and no area `m` is 0, or 1 if inverted. Areas with width or height 0 aren't sent, because the ellipse formula divides by the half size. Test: a blur with an area that isn't there yet leaves the picture as it is; with a mask and count 0 the clip shows nothing.

### S4. §4.1: the way from the file's picture to the drawn one covers only the middle of an area

- **Part 1.** For flips `across` and `down` are negative (`src/playback/placement.cpp:55-62`). `x' = (x − left) / across` is right for the middle, but a width divided by `across` becomes negative, and a turned area must turn the other way when exactly one side is flipped. With `fit` stretch a turned rectangle isn't a rectangle any more on the screen.
- "`feather`: of the picture's height" and "`corner`: of the shorter side" don't say which height and side: those of the file's picture or of what is drawn after `fit` cover.
- **Fix:** sizes are `width / |across|` and `height / |down|`; the angle changes its sign if one side is flipped; angle, corner and feather are applied in target pixels; the height is that of the whole file picture as drawn, `place.height / |down|`. Add a test with `flip_x` and a turned area off the middle.

### S5. §4.1, §4.2: rules that aren't there

- **Parts 1 and 2.**
  - `validate_document` isn't mentioned. `check_effects` and `check_clips` need: 1 to 8 areas, 1 to 2000 places in strict order, one place only at 0, the limits, no usual values stored; for `amount_keyframes`: at least one, in order, within the limits of the type, not together with `amount_percent`.
  - `effect_amount` for an effect without an amount (`mirror`) has no rule. `setting_not_available` exists and fits.
  - `set_mask` and its new errors need sentences in `src/operations/describe.cpp`, and two tests count the tools (`tests/operations_test.cpp:172`, `tests/agent_test.cpp:212`).

### S6. §4.1: other operations and the window don't know masks

- **Part 1.**
  - **`copy_properties`:** masks on effects come along with `effects`, but `Clip.mask` belongs to no part. "Make the others look like this one" and "Paste properties" leave the crop out without a word. Put it into `place` and say so in the description.
  - **Slip, `replace_clip`, copied effects:** say what happens to areas that move. On a slip their times must stay (they are on the content), unlike the keyframes of B2. In another file they mean nothing.
  - **Preview:** drawing the edge needs the way from the picture to the canvas. The plan names only `toPicture`, the other way. Both must use the playhead's time, because of keyframes, and leave out or include `shake` on purpose.
  - **Moving masks in the editor:** not said what dragging or the sliders do to a mask with 300 places. Simplest: such a mask can only be removed, inverted and given another soft edge; its places can't be dragged.

### S7. §4.1, §4.2, §4.5: prompt and evaluations contradict the new abilities

- **After part 1** the prompt still says "blurring only a part of the picture, such as a face" isn't supported (`src/agent/prompts/system_v4.md:15`), because §4.1 removes only "cropping". Next to the new "A part of the picture: … `set_mask`" the model gets two opposite rules. Replace it with "blurring faces or anything else that moves", and remove that in part 4.
- **After part 2** case 15, "Blur the last 5 seconds", fails for a model that follows the new prompt: `check_blurred_end` demands a split at 40 s and no effects on a clip that begins before (`evals/eval_agent.py:195-210`). It must accept keyframes too.
- **After part 5** case 13, "Remove the background", expects that nothing changes (`evals/eval_agent.py:328`). It must turn around, as case 16 does in part 4.
- `Animation.value_at` in `evals/support/document.py` has a fixed list of easings; `overshoot` and `bounce` would raise a `KeyError` there.

### S8. §4.4: with `zoom_percent` the face can leave a vertical picture

- **Part 4.** `x_percent` ends at ±100. For 1920 × 1080 in 1080 × 1920 that is almost enough at zoom 100, but not above:

| `zoom_percent` | scale | face in the middle up to `fx` | middle of the face visible up to `fx` |
|---|---|---|---|
| 100 | 316 | 0.82 | 0.97 |
| 150 | 474 | 0.71 | 0.82 |
| 200 | 632 | 0.66 | 0.74 |
| 300 | 948 | 0.61 | 0.66 |

- "±100" is in the text, but not that the face is then outside. Very wide pictures pass the limit of 1000 for the scale too (21:9 in 9:16 at zoom 300: about 1244).
- The formula also forgets `flip_x` (the sign of `fx − 0.5` turns) and a rotated clip.
- **Fix:** lower the zoom to the largest at which the face stays centred over the whole clip, and add a note; limit the scale to 1000; use `1 − fx` for a flipped clip; refuse a clip with a rotation. Or widen `x_percent` and `y_percent` to ±500, a change of limits that plan 21's rule allows.

### S9. §4.4: small faces can slip out of their blur

- **Part 4.** Places are left out if a line meets them "within 10 thousandths", later 20. The ellipse is 1.4 times as wide as the box, so it has 0.2 box widths to spare on each side. For a box 40 thousandths wide (77 pixels at 1080p) that is 8. The reduction may therefore uncover part of a face, most of all far away ones.
- **Fix:** tolerance = the smaller of 10 thousandths and a tenth of the box's width or height; over 2000 places: two areas, or stop with a note, not a larger tolerance. Also look by hand at a close-up: `blur` 60 has a radius of 6 % of the picture's height, whatever the size of the face. I can't say without trying whether a face that fills the picture is still recognised; `pixelate` has the same limit.

### S10. §4.4: the planned edits would answer under "captions"

- **Part 4.** `ToolRunner::planned_edit` puts everything that isn't a cut under the key `captions` (`src/agent/tool_runner.cpp:115`). `blur_faces` would answer `"captions": {"count": 2}`, and the model may tell the user about captions.
- **Fix:** plan 25 adds `PlannedEdit::made` for this (its §4.6). Say: `faces`; if plan 25 isn't built, add that field here. Also name the two lists: `planned_edit_tools()` for the two edits, the perception tools for `list_faces`.

### S11. §4.4: "make it vertical" needs plan 26, which isn't in the table

- **Part 4.** The prompt calls `resize_project`, which doesn't exist yet and is only specified in plan 26. The table of parts says "Needs: part 1". Without plan 26 the prompt names a tool that isn't there.
- Case 16 also needs footage: it runs without an index, so `blur_faces` could only answer that nothing is indexed. `evals/support/footage.py:11` and `evals/desktop_agent.py:134` need the layer `faces`, and the case an index with a face.
- **Fix:** add plan 26 to "Needs", or "if plan 26 is built, the sentence about vertical video; otherwise that plan adds it". Name the evaluation files.

## Minor findings

- **M1. §4.0, §4.1:** there is no `u` in `effect.frag`; the function is `inside()`. `before` holds the earlier picture only for effects with more than two passes (`keeps_before` in `effect_chain.cpp`), so "the effect's last pass" needs `keeps_before` for every effect with a mask, also those with one pass. The new block must go into `effect.vert` too, which has a copy of it.
- **M2. §4.1:** `area_at` returns whole thousandths. One is 1.9 pixels at 1080p and 3.8 at 4K, so a slow area moves in visible steps. Return decimals.
- **M3. §4.1:** `VideoLayer` and `LayerPicture` hold `std::vector<Effect>`, the document's struct. Say what holds an effect's `MaskNow` (a new struct in `scene.hpp`), and that `LayerPicture` gets both. `covers` takes only a `Placement` and is called at `scene.cpp:140`, `preview.cpp:152` and 158: name these three, for masks and for `transparent`.
- **M4. §4.2:** `EffectValues` are whole numbers. Decide whether a moving amount is rounded to 1 %; a slowly growing blur would change in small steps. Decimals in `EffectValues` cost little.
- **M5. §4.2:** the buttons for keyframes work with a property name alone (`ValueSlider.animates`, `EditorSession::setKeyframe`). For an effect's amount they also need the effect, and `selection.animated` must tell two effects apart.
- **M6. §4.3:** the table tests only `chroma_key` with green. Add `luma_key` at 20 and 10 %: brightness 0.1 gives 0, 0.2 gives 0.49, 0.3 gives 1; at -20: 0.75 gives 1, 0.8 gives 0.51, 0.86 gives 0. And a blue screen (40, 70, 180) at hue 240: opacity 0.05, at hue 225: 0. So for blue the agent should be told 225, not "220 to 240".
- **M7. §4.3:** "group 'Cut out'": neither `EffectKind` nor the menu has groups. Say whether it is a new field.
- **M8. §4.4:** "last in the lane that makes `motion`" puts faces after the descriptions of shots, which wait for the network and can take many minutes. Put them right after `motion`, before `make_captions` (`analyze.cpp`, `run`). If the layer `shots` failed there are no boundaries: say that faces are then made without them. `ease_in_out` between keyframes 500 ms apart stops the movement at each of them; `linear` between inner keyframes is smoother for someone who walks.
- **M9. §4.5:** the clip block's "Preparing" is in step 5 of plan 29 (§4.8), not in step 1. Add it to "Needs" or make it here.

## Readiness

- **Part 1:** B1 and S1 to S4 change the structs and the shader block, so they belong in the text first. No question to the user is needed beyond proposal 4. A short look at the changed passages is enough afterwards.
- **Part 2:** ready after B1 and B2. It can be built before or after part 1.
- **Part 3:** ready now. The formulas give the values of the table. Proposal 1 only decides when.
- **Part 4:** not ready. B3 and B4 change what the tools do. After that it can stay in this file, but it needs a fresh review. It should be built after plan 26, or without the sentence on vertical video.
- **Part 5:** needs a spec of its own, after plan 29 has passed. What is here is a good outline: the recipe, the shader, text behind a person. It can't be built from it.

## Proposals of §6

I don't decide them. All four are clear enough to be decided.

| # | Clear? | What depends on it |
|---|---|---|
| 1 Order | Yes | Only when each part comes. Parts 1, 2 and 3 are independent. Part 4 also wants plan 26, part 5 plan 29. |
| 2 Every video is searched for faces | Yes. Say also that the places of faces are then stored in the project file, and whether there is a switch in the settings. | Part 4: the layer, the time for indexing, old projects are indexed once more when opened |
| 3 No tracking of any object | Yes | Only what the agent says it can't do |
| 4 Crop before effects | Yes. Worth adding: then a blur also softens the cropped edge, and a vignette still follows the uncropped picture. | Part 1: the order of the passes. Changing it later would change existing projects. |

**New decisions for the user:** what happens to blurred faces when a clip shows more of its file (B4), and stabilising together with masks, faces or persons (B5).
