# Plan 28, goldfish review, round 2

| Field | Value |
|---|---|
| Reviewed | `plans/28-masks-and-tracking.md`, working-tree file, git blob `8d07763fa1c95db96d5eead7b40fbe6a66de69f0` |
| Commit | `a387558` (with uncommitted changes of others in the folder) |
| Date | 2027-01-01 |
| Scope | Parts 1 to 4, each judged separately; of plan 31 only whether it fits |
| Reviewer | A fresh reader without memory of the discussion. Nothing was built or run. Round 1 was opened only after the findings below were fixed. |

## Verdict

| Part | Verdict |
|---|---|
| 1 Masks | **Changes needed**: 1 blocking finding (B1) |
| 2 Moving effects and looks | **Changes needed**: nothing blocking, but S7 and S8 |
| 3 Green screen | **Passed** |
| 4 Faces | **Changes needed**: 2 blocking findings (B2, B3) and most of the should-fix ones |

## Comprehension

**What it does.** A clip, or a single effect of a clip, can get a mask: up to eight rectangles or ellipses, which count as one area together. On the clip it cuts the picture; on an effect it says where the effect works. Effect amounts, rotation and the four look values can change over time. Two new effects make a colour, or dark or bright parts, transparent. Faces are found while a video is indexed. The agent's tools, and the window, can blur them or move the clip so that a face stays in view.

**Main decisions.**

- Areas are measured in the file's upright picture and at source times, so they stay on the subject when the clip is moved, fitted, trimmed or split. The playback code converts them into the drawn picture for each frame; the shader gets ready numbers.
- Tracking only fills in ordinary masks and keyframes. The document knows nothing about faces, but for one field: `searched`, the part of the file in which the places are known. Outside it the effect covers the whole picture.
- `set_effects` no longer carries masks or keyframes. An effect that stays keeps them; `was` says which one it is. `set_mask` and `set_keyframes` name an effect by its type and, if needed, its place in the list.
- The clip's mask comes before all effects. An effect's mask mixes the picture from before the effect with the one after it, in the last pass.
- The names of the animated properties move into one table.
- Following works shot by shot; nobody is recognised again after a cut.

**Order.** Masks, moving effects, green screen, faces. Only part 4 needs another part (1). Parts 1 and 2 share the rule of §4.0: the one built first makes it.

## Findings

### Blocking

**B1. Nothing can change only the soft edge or "invert" of a moving mask (part 1, §4.1 Operation, Window).**
The window promises that a mask with several places can be inverted and given another soft edge. But `set_mask` only takes a whole `mask`, with its areas, or `remove`. Sending the areas back doesn't work:
- after a trim or split, places lie outside the clip, and the operation refuses those (`outside_clip`);
- a mask with `searched` refuses new areas (`mask_is_searched`), and that is every mask of `blur_faces`;
- the agent sees only a count of more than 10 places, so it can't send them at all.

The text also doesn't say with which rule inverting a mask with `searched` is refused. *Followed literally:* these controls always fail, and the agent can't soften the edge of a face blur.
*Fix:* make `areas` optional in the `mask` of `set_mask`. Without it, the clip or effect must have a mask; its areas and `searched` stay, and only `feather_percent` and `inverted` change. Inverting with `searched`: `mask_is_searched`. Add a case for each.

**B2. The shots layer isn't a list of cuts (part 4, §4.4 Joining, Following).**
`build_shots` splits every shot over 10 s into equal parts and joins a shot under 1 s to its neighbour (`src/analysis/shots.cpp:12-46`, `src/analysis/shots.hpp:41-43`). `Shot` has no mark that tells a real cut from a made one (`src/footage/footage.hpp:43-47`). The plan ends all faces at each boundary, chooses a face anew there, and puts a `hold` and a new keyframe there. *Followed literally,* in an interview of 30 s without a cut:
- every face gets a new id at 10 s and 20 s;
- the followed picture jumps at those times, because the mean over ±750 ms stops at the boundary, and it may jump to the other person;
- `blur_faces` with one chosen id blurs that person for 10 s at most, and then shows the face.

This also doesn't carry out the user's decision, which speaks of shots. None of the tests has a shot over 10 s.
*Fix:* keep real cuts apart from made boundaries. Either the shots layer stores which boundaries are cuts (then say what happens to projects already indexed, because a ready layer isn't made again, `analyze.cpp:182`), or a boundary counts only if no face box overlaps by 0.3 from one side to the other. Use only those in `join_faces` and `follow_face`, and add a test with one take of 25 s.

**B3. Clips in which no face was found (part 4, §4.4). Needs a decision by the user.**
A mask has 1 to 8 areas (§4.1), so an effect "searched, no faces" can't be written, and the text doesn't say what `blur_faces` does then. Two things go wrong:
- *First call:* if the clip simply gets no effect, nothing protects it later. Trim or slip it by more than 30 s, and a face appears without a blur and without a warning. That is against the rule "Where faces haven't been looked for, the whole picture is blurred".
- *Second call:* a clip that was slipped to a place without faces is blurred as a whole. The window says "Blur faces again", but the tool has no valid mask to write.

*Fix:* say what is stored. One way: an area with a single place of width 0, plus `searched`; then nothing is blurred inside and everything outside. The consequence for the user: clips without faces get an effect too. The other way: no effect, and a note that says so; then the second call removes the old effect.

### Should fix

**S1. The blur goes at the end of the list, where earlier effects have already moved the face (part 4, "Its own effect").**
The mask is measured in the file's picture, but `mirror` shows one half on both sides, and `glitch`, `wave` and `zoom_blur` move pixels too (`effect.frag`, `mirror`, `glitch`, `wave`). *Followed literally,* on a clip with `mirror` the second copy of the face is visible. *Fix:* put the effect at the **beginning** of the list (`replace` with `was` can do that). Say what happens if the user later moves it behind one of these. Test with `mirror`.

**S2. At the start and end of a file, a dissolve blurs the whole picture (§4.1 `searched`, §4.4).**
`source_ms` isn't limited to the file: during a dissolve it is negative for a clip that starts at source 0, and past the end for one that ends with its file (`src/playback/scene.cpp:73-76`), while `source_frame` holds the first or last picture (`scene.cpp:38-46`). `searched` lies "within the file". *Followed literally,* each of the many clips that start at 0 and come in with a dissolve is fully blurred up to the cut, and then suddenly clear. *Fix:* limit `source_ms` to the file's length (0 to `duration`) before comparing it with `searched`. Add the case `searched` 0-1000, time -200: not blurred outside the areas. Say also that a `searched` with equal ends contains nothing, not even its one time: after `replace_clip` at 0 the first picture is at exactly 0.

**S3. `follow_face` and `blur_faces` don't get what they need to know about the file (part 4).**
A planned tool gets the document, its arguments and `FootageIndexes` (`src/agent/tools/planned_edits.hpp:36-38`), which hold a file name and layers only (`footage.hpp:134-137`). Following needs the picture's width and height, and `blur_faces` the file's length. *Fix:* give `PlannedEditTool::plan` the `AssetInfo`s (`PerceptionContext::assets` has them, and the window has them too), and name the places that change: `planned_edit_tool.hpp`, `tool_runner.cpp`, the present four tools. Also, `agent` may not include `playback` (`tests/layers_test.cpp:24`), so `contain_rect` isn't available: say that the size is worked out in `face_tools.cpp`, or that the dependency gets a decision.

**S4. `set_mask` refuses the ellipses of large faces (§4.1 Operation against §4.4).**
The operation takes sizes of "0 to 100 of the picture"; the document allows 300. `blur_faces` makes areas 1.4 times as wide and 1.6 times as high as the face. A face that takes 63 % of the height gives 101 %: `value_out_of_range`, and because a group is all or nothing, no clip is blurred. The model's "generous" areas at an edge have the same limit. *Fix:* the same limits as in the document: -100..200 for the place and 0..300 for the size. Test a face 70 % high.

**S5. Face ids belong to a file, but `faces` can go to many clips (part 4, tools table).**
`blur_faces` takes a whole track and a list of ids. Ids are made per file, so `faces: [1]` means another person in each file. A person who should be blurred can stay visible. *Fix:* allow `faces` only if all given clips show one file (`params_invalid`), or make the ids that `list_faces` gives unique across files.

**S6. How `searched` stays hidden from the model but still works (part 4, "`searched` and `set_mask`").**
`OperationSpec` has one schema. The model gets it (`src/agent/tools/tools.cpp:13-18`), params are checked against it, and **fields it doesn't know are dropped without a word** (`params.cpp:203-212`). The recorded params go through it too (`apply_group.cpp:18-20`), and a proposal is replayed from them. *If the field is left out of the schema,* as the text can be read, the blur loses `searched` when it is applied, recorded or replayed. *Fix:* say that the operation's schema has `searched`, that `tool_definitions` in `tools.cpp` takes it out for the model, and that `ToolRunner::dispatch` refuses it before the edit, and with which rule. Test: apply a proposal made by `blur_faces`; `searched` is still there.

**S7. The window with several clips selected (§4.0, parts 1 and 2).**
- "The window always sends" `effect_index`, but the index "needs exactly one clip". With several clips, "Only here" would always be refused.
- It sends `add` with all settings of the clip selected last. If that clip's amount isn't animated but another one's is, the whole edit fails with `amount_is_animated`, even when only the switch was used. In the other direction, the amount is left out, and the clips without keyframes fall back to the usual amount.

*Fix:* with several clips, `set_mask` goes without the index, only if the type is clear in each. An effect whose amount is animated on some of them but not all is not editable there, like the present `unclear`. A window test for each.

**S8. The agent can't see an amount's keyframes (part 2, §4.2).**
`effects_view` (`src/operations/support/properties_view.cpp:45-60`) shows one amount per effect, from `values_of`, which now needs a time. The plan says what this file shows for masks, but nothing for amounts. *Followed literally,* an effect from second 10 to 12 looks like an effect with one number, often 0. The agent can't correct it, and the case tables, which compare this view, can't check it. *Fix:* give the form, such as the `keyframes` / `value_at_start` / `value_at_end` of `add_animations`, in place of `amount_percent`. Also name `keyframe_places` in `src/app/editor/models.cpp`, which draws the keyframes on the clip's block from `animations` only, and `same_effects`, which must compare the amount's keyframes.

**S9. The window rounds every number to a whole one (part 1).**
`generic` in `src/app/editor/editor_session.cpp:44-45` uses `llround`, and `ValueSlider` shows and commits whole numbers. So a mask that is dragged on the preview jumps in steps of 1 %: 38 pixels at 4K. Plan 24 changes this in its window chapter (line 245 there), but plan 28 only points to §4.5 of that plan, for `number` in `check_params`. *Fix:* name both changes here, "if plan 24 isn't built".

**S10. Two easings for one keyframe (part 4, "Keyframes").**
An easing says how a keyframe goes on to the next one (`document.hpp`, `Keyframe`). The last keyframe of a shot must be `hold`, but the text also says "`ease_in_out` at the first and last of a shot". With `ease_in_out` there, the picture glides over the cut. *Fix:* "`ease_in_out` from the first to the second and from the last but one to the last; the last of every shot is `hold`; if a shot has only one, `hold`."

**S11. "Follow the face" in the menu does nothing in an ordinary project (part 4, Window). Needs a decision by the user.**
With a 16:9 file in a 16:9 project and `zoom_percent` 100, `w = W`, so x and y are limited to 0. The clip gets the scale 100 and keyframes of 0: an undo step without any effect. The menu has no zoom to choose. The same call from the agent does nothing either. *Fix:* if the picture doesn't reach past the canvas in any direction, change nothing and say "zoom in, or make the video vertical". Or the menu uses a zoom such as 150.

### Minor

**M1. Limits of `overshoot` and `bounce` (§4.2).** "Values are limited to the property's limits", but `value_at(keyframes, at)` doesn't know the property. It is called directly for texts (`scene.cpp:165,168`), sound (`audio_plan.cpp:18`), the agent's view (`properties_view.cpp:37,39`) and the window (`editor_session.cpp:171`). A falling `overshoot` gives a volume or opacity below 0. Say where the limit is applied: best inside, with the limits as an argument, or all five places.

**M2. The place of width 0 before a face appears (§4.4).** "Before the first: the same as there" means that an area without such a place shows its first ellipse from the beginning. The text asks for one only at the end of a face in a shared area. Say: one at the start of `searched` if the face isn't there yet, and one after the last place of every face that ends; "Fewer places" never leaves them out. Add a test.

**M3. `faces_not_searched` (§4.4).** Name its `key` for `new_issues`, which compares issues before and after by it (`edit_issues.cpp`). `find_issues` is only called by the agent (`agent_loop.cpp:50,53`), so the clip's block must work it out itself (`item_rows` in `models.cpp`); the clip's range and `searched` are enough. Effects and clips that are switched off shouldn't count.

**M4. Times of the pictures (§4.4).** The filter has `fps=5` without `start_time=0`, which `motion.cpp` needs "because a picture can begin late". If the time is counted from the picture's number, all places of such a file are too early. Use `fps=5:start_time=0`, or take the time from the frame.

**M5. `follow_face` and what the clip has already.** It sets a constant scale and so ends an animated one without saying so. "A clip with a rotation" must include rotation keyframes (part 2). Say both.

**M6. Texts that become untrue.** The description of `set_effects` ("the whole picture for the whole clip", `set_effects.cpp:128`) and of `set_keyframes`; in `system_v4.md` "a colour for a moment only: split around the moment first" (part 2), not only the sentence of plan 21.

**M7. Places not named.** The case file is `tests/cases/operations/effects.json`, not `set_effects.json`. `frame_drawer.mm:400` decides by `effects.empty()` whether a clip goes through the work picture. `describe_index` in `models.cpp` lists the layers of a file. New tools need their texts in `activity_of` (`src/agent/progress.cpp`, unfinished work of plan 30). The tool count also changes in part 4, by three.

**M8. Small gaps in §4.0.** Say that `was` isn't allowed with `remove` either, which rule answers an index given with several clips, and that an index past the end is `effect_not_found`.

**M9. Plan 31, §4.3.** Its rule refuses stabilising together with a moving *mask*. Its title and §6 also speak of faces, but a clip that follows a face has keyframes and no mask, so it isn't caught, and stabilising moves the face away from the place that is followed. Add it to plan 31 or say that it is accepted. Otherwise the two plans fit: part 4 and stabilising point to the same decision, and plan 29 names it too.

**M10. Stills, if plan 24 is built.** Plan 24 gives a still one shot and skips most layers. Plan 28 only says "files without video". Say whether a photo is searched for faces; if not, `blur_faces` must say so.

## What was checked and is right

- **Numbers of part 3:** all rows of both tables recalculated from the formulas: same opacities; colours within 1 (110, 150, 115 gives 134.4, 140.3, 139.4). The two new rows make the description of `set_effects` about 2800 characters long; the test allows 3600.
- **Curves:** `overshoot` at 0.5 is 1.0877, `bounce` at 0.5 is 0.7656.
- **Drawing table of part 1:** edges, soft edge (pixel 16: 135.5; 7: 0; 24: 255), `fit` cover, flips and the sign of the angle fit the formulas and `placement_of`.
- **Following:** scale 316, `w` = 3412.8, x = ∓63.2, zoom 105. **`searched`:** 10-60 s for the clip 40-50 s of 60 s; 5-10 s blurred after the move. A box lies wholly inside its ellipse of 1.4 × 1.6 (0.90 at the corners).
- **Claims about the code:** how `ClipEffects.qml` saves; the two places that fill `LayerPicture`; the three callers of `covers`; `keeps_before`; all six rows of the table of animated properties; `playheadChanged`; `shift_keyframes`; the key `captions`; case 15 and `value_at` of the evaluations; the quoted parts of `system_v4.md`.

## Readiness

| Part | Could it start now? |
|---|---|
| 1 | No. B1 blocks the operation's params. With it, S4, S7 and S9 should go in, because they change the same params and the window. |
| 2 | Nearly. The document, drawing and table could start; S8 (what the agent sees) and S7 (several clips) have to be answered before the view and the window. |
| 3 | Yes, apart from the user's "yes" to §6. |
| 4 | No. B2 and B3 change what is stored and how faces are joined. S1 to S6, S10 and S11 then decide whether the result is right. |

## The proposals of §6

| Proposal | Clear enough to decide? |
|---|---|
| 1, the order | Yes. Nothing in the code speaks against it; 2 and 3 don't need 1. |
| 2, every video is searched | Yes, with one addition: projects that exist already are searched too when they are opened, because a layer that nobody has tried counts as work (`has_work`). §5 gives the time: about 20 s for 10 minutes, plus decoding. |
| 3, only faces | Yes. |
| 4, crop before effects | Yes; the three examples make the consequence clear. |

## Round 1's findings

Read after everything above was written; nothing above was changed because of it, except two line numbers that were off.

| Finding of round 1 | Answered now? |
|---|---|
| B1 The panel deletes masks and keyframes | Yes, §4.0. Open only with several clips selected (S7). |
| B2 Places that know the animated properties | Yes, §4.2; all rows checked against the code |
| B3 Following stops at the first cut | Yes in its rules. But they rest on a layer whose boundaries aren't always cuts (B2 here). |
| B4 A blurred face is seen again | Yes, `searched` and 30 s. Open: clips without a face (B3 here) and dissolves at the ends of a file (S2). |
| B5 Part 5 and plan 29 | Yes: moved to plan 31, which lists all its points; the rule for stabilising is in both plans. M9 remains. |
| S1 The model sees the stored form; a forgotten `mask` | Yes. The new param `searched` brings a similar question (S6). |
| S2 A type that is there twice | Yes: `effect_index`, `was`, an effect of its own for faces. Its place in the list is wrong (S1 here). |
| S3 No mask against no area | Yes, with tests |
| S4 From the file's picture to the drawn one | Yes, with tests |
| S5 Missing rules | Yes |
| S6 Other operations and the window | Yes, but the controls promised for moving masks can't work (B1 here) |
| S7 Prompt and evaluations | Yes; case 13 went to plan 31 |
| S8 Zoom | Yes; recalculated |
| S9 Small faces | Yes |
| S10 Answers under `captions` | Yes |
| S11 Plan 26 and case 16 | Yes |
| M1 to M7 | Yes |
| M8 Place of the layer, easing | The place and the missing `shots`: yes. The easing is changed, but now contradicts `hold` (S10 here). |
| M9 "Preparing" | Yes, in plan 31 |
| Proposal 2: is there a switch in the settings? | No. That the places are stored is said now; a switch isn't mentioned. |
