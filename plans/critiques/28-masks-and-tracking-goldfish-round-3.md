# Goldfish review of plan 28 (masks and tracking), round 3

| | |
|---|---|
| File | `plans/28-masks-and-tracking.md`, working tree |
| `git hash-object` | `06df46c15fd41fb7a6b21e963b25bb2e990b16c1` |
| Commit | `a387558` |
| Date | 2027-01-01 |
| Scope | Parts 1 to 4, each judged separately |
| Reviewer | A fresh reader without memory of the design discussion. Review only: nothing was built, and no tests or models were run. The findings were written before round 2 was opened. |

## Verdict

| Part | Verdict |
|---|---|
| 1 Masks | **Changes needed**: one missing rule (finding 3), a sentence or two |
| 2 Moving effects | **Passed** |
| 3 Green screen | **Passed** |
| 4 Faces | **Changes needed**: findings 1, 2, 4, 5 and 6 |

2 blocking, 4 should fix, 6 minor. Finding 4 needs a decision by the user.

## Comprehension

**What it does.** A clip gets an optional mask that cuts its picture, and each effect gets an optional mask that says where it works. A mask has 1 to 8 rectangles or ellipses, measured in thousandths of the file's upright picture, so they stay on the subject. An area can have places at source times, and so it moves. The amount of an effect, the rotation and the colours can have keyframes, with two new curves. Two new effects make a colour or dark and bright parts transparent. When a video is indexed, Apple's Vision finds faces. Three agent tools list them, blur them, or make the picture follow one. They only produce ordinary operations.

**Main decisions.** `set_effects` never changes the mask or keyframes of an effect that stays; `was` says which effect is meant. The crop comes before the effects. `searched` says which part of the file was searched for faces; outside it the whole picture is blurred. The face blur is an effect of its own at the beginning of the list. A clip without a face gets nothing. Faces end at real cuts, and following chooses a face again in every shot. If the picture can't move, following does nothing. The search can be switched off in the settings.

**Order.** 1 masks, 2 moving effects, 3 green screen, 4 faces. Only part 4 needs another part (part 1).

## Findings

### Blocking

**1. At a cut, mask and keyframes change one frame too late (part 4; §4.4 "never beyond a cut", "exactly at the cut").**
The picture shown at a source time is the *nearest* frame of the file, not the one that is running: `source_frame` uses `divide`, which rounds halves up (`src/playback/scene.cpp:38-46`, `src/document/timeline.hpp:27-28`). The mask is worked out at the exact `source_ms` (`scene.cpp:73-76`). So a picture appears up to half a file frame before its own time.
Calculated for a file of 30 fps in a project of 60 fps (the default), cut at file frame 31 (1033 ms): project frame 61 has `source_ms` 1016.67 and already shows file frame 31, but the mask is still that of the shot before. The new person's face is visible without a blur for one frame, at every such cut. `follow_face` shows the new shot for one frame at the old place, a visible jump.
*Fix:* the boundary for places and keyframes isn't the time of the cut but the moment from which its picture is shown: half a file frame earlier, rounded down (the tools get `AssetInfo.fps_num/den` already). For the blur, better still let both faces overlap the cut by one file frame. Add a test through `scene_at`: 30 fps in 60 fps, every project frame around a cut.

**2. The boxes are taken from a picture up to 100 ms later than their time (part 4; §4.4, `fps=5:start_time=0`).**
FFmpeg's `fps` filter rounds to the nearest step unless told otherwise and keeps the last picture of a step. Tried with numbered frames at 30 fps and exactly this filter: the picture given out at 0.2 s is that of 0.267 s, at 1.0 s that of 1.067 s. For `motion.cpp:30` this doesn't matter; here it does:
- The blur runs about 70 to 100 ms ahead of every moving face. This uses up part of the 0.2 of the width to spare, or all of it with a fast movement.
- With a cut at 1.033 s, the sample "1.0" shows the new shot already. Its box lies before the cut in time, so it is joined to a face of the old shot, or pulls that face's mask away in its last 200 ms.

*Fix:* `fps=5:start_time=0:round=up`. Tried: the pictures are then exactly those of 0, 0.2, 0.4 s. Add the word and the reason, and a test with a file whose frames can be told apart.

### Should fix

**3. Nothing refuses places that are out of order (part 1; §4.1, table of rules).**
Places must be "strictly increasing" in the document, but no rule of `set_mask` covers this. Times given in the wrong order, or two timeline times that become the same source ms on a slow clip, only fail in `validate_document` (`src/operations/registry.cpp:72`). That throws `InvariantViolation`, "a bug in an operation" (`src/operations/AGENTS.md:54`). `ToolRunner::run` catches only `OperationError` (`src/agent/tool_runner.cpp:56-62`), so one wrong call of the model ends the whole run instead of being answered. `set_keyframes` has the rule `keyframes_not_increasing` for this (`set_keyframes.cpp:86-91`).
*Fix:* add a rule, for example `places_not_increasing`, checked after the conversion to source times, and a case for it. The same function can refuse `searched` with `start_ms` after `end_ms`.

**4. With several clips selected, the window removes face blurs that it doesn't show (parts 1 and 4; §4.0). Needs a decision by the user.**
"Effects with `searched` aren't listed then", but "`remove` takes away both". The x on a listed blur sends `remove` with the type (`ClipEffects.qml:47-54`), and "Reset" sends an empty `replace` (`ClipEffects.qml:77`). Both also delete the blur on the faces, and nothing in the list says so. `faces_not_searched` doesn't report it, because the effect with `searched` is gone. This goes against §2.7, "too much blur is better than a face nobody noticed".
*Decision:* may "remove" by type take away the blur on faces? *Proposal:* no. `remove` keeps effects with `searched` unless the clip has no other of that type, and the window lists the face blur for several clips too, as a row "Blurred faces" with only an x. An empty `replace` still removes all.

**5. Blurring one more face, or another one, uncovers those blurred before (part 4; §4.4 "Its own effect", "No face, no effect").**
A second call gives the one effect new places. So `blur_faces` with face 1 and then with face 2 leaves only face 2 blurred. And in a call with `faces` for several clips, a clip in which none of these faces is seen loses its blur completely, since "no face" then "means none of these". The plan says only that a face that isn't chosen "stays visible"; here one *becomes* visible. "Also blur the man" is an ordinary request.
*Fix:* the description of `faces` says "all faces that should be blurred, also those that are already". With `faces` given, a clip without any of them keeps the blur it has, or the answer names every clip whose blur was removed or now has fewer faces. Test: two calls one after the other.

**6. The agent can't see which effect is the blur on the faces, and "make it stronger" blurs the whole picture (part 4; §4.0, §4.1 `properties_view`).**
`add` never means the effect with `searched` and "adds one at the end" if there is no other. So for "blur the faces more", the usual call (`set_effects`, blur, a higher amount, as `system_v4.md` says: "To change one effect, add it again with the new values") puts a second blur over the whole picture of the clip. The only right way is `replace` with `was` for all effects. Nothing tells the model so, and what `properties_view.cpp` is to show of a mask doesn't include `searched`.
*Fix:* the view marks such an effect, for example `"made_by": "blur_faces"`, also in the list of `effect_ambiguous`. One sentence in the description of `set_effects` or in the prompt says how its strength is changed. Or `blur_faces` takes `amount_percent`. Evaluation or test: a stronger blur on faces leaves one effect.

### Minor

**7. Two faces that meet at a cut need two areas (part 4; "Areas for faces").** Between two faces in one area there must be a place of width 0. At a cut the first ends and the next begins at the same ms, and places must be strictly increasing. So shots with five faces each need ten areas, and the rule for "more than 8 at once" doesn't fit: there are never more than five. *Fix:* say that without a gap, the last place of the first face is repeated 1 ms before the next one's first place, without a place of width 0; or count the faces on both sides of a cut as "at once".

**8. `unclear` isn't what §4.0 says (parts 1 and 2).** It doesn't mean "a value that differs", but "the clip selected last has two effects of this type" (`ClipEffects.qml:97`), and it hides the controls instead of disabling them. The panel knows only the effects of that one clip. For "animated on any of them" and "one of the clips has two" `EditorSession::selection()` must go over all selected clips, as it does for `animated` (`editor_session.cpp:399-405`). *Fix:* name this place.

**9. The switch in the settings misses two places (part 4).** `EditorSession`, where the window's menu will make the indexes as `makeCaptions` does (`editor_session.cpp:785-789`), doesn't know `ModelSettings`, so it can't fill `faces_off`. And `describe_index` gets only the layers (`models.cpp:119-169`): with the switch off every video would say "Partly indexed" for ever. *Fix:* say how the session gets the switch, and that a pending layer `faces` isn't counted there while it is off.

**10. Running the tool again on an effect that is off, or with the other type (part 4).** "That one gets the new places" leaves `enabled` false, and the answer would still say that faces are blurred. And `pixelate` after `blur` leaves two effects, because only one "of this type" is looked for. *Fix:* the tool switches its effect on, and looks for an effect with `searched` of either type, which it replaces.

**11. A face that is only seen during a dissolve (part 4).** A dissolve shows up to half its length before and after the clip's own range (`scene.cpp:55-59, 134-146`). "No face in the clip's own range" gives such a clip no blur, without a later trim. The accepted consequence in §4.4 names only trimming and slipping. *Fix:* look at the range that is shown, transitions included.

**12. Following, in numbers (part 4).** The face should stand at 40 % of the height, so the formula for y is `−10 − (fy − 0.5)·h / H·100`, and the condition for the zoom isn't "the same" as for x but `|0.1 + (fy − 0.5)·h / H| ≤ 1`. And the size of the fitted picture must be rounded like `contain_rect` does (607.5 becomes 608): then the scale is 315.8, rounded up to 316 as the test wants; without this rounding it is 316.05, and rounding up gives 317. *Fix:* write both down.

## What was checked and is right

- **Part 1, drawing table:** recalculated. Pixel 16 with the soft edge 135.5, pixel 7 black, pixel 24 white; cover of 128 × 64 gives the left half; `flip_x` gives the right quarter; `searched` at 1500, -200 and 0-0.
- **Part 2:** `overshoot` at 0.5 is 1.0877 and `bounce` 0.7656. The six places in the table and the five callers of `value_at` are right.
- **Part 3:** every row of both tables, calculated from the formulas: the same opacities, colours within 1.
- **Part 4:** x = ∓63.2, `w` = 3412.8, zoom 105; 10-60 s for the clip 40-50 s. `build_shots` splits and joins as described, and its last-line split into `detect_cuts` works.
- **Claims about the code:** the three callers of `covers`, `keeps_before`, `effects.empty()` in `frame_drawer.mm`, the two places that fill `LayerPicture`, `generic` with `llround`, `playheadChanged`, `keyframe_places`, the key `captions`, that unknown params are dropped, case 15 and `value_at` in `evals/`, and the quoted sentences of the prompt.
- **The decisions of §6** are carried out by the text. Consequences that it doesn't name are in findings 4, 5 and 11.

## Readiness

| Part | Could it start now? |
|---|---|
| 1 | Yes for the document, playback and drawing. For the operation, finding 3 needs its rule first. Finding 4 concerns `remove`, which §4.0 puts into this part's rule for `set_effects`; until part 4 nothing has `searched`, so it can also be answered then. |
| 2 | Yes. Finding 8 is a note on where to look. |
| 3 | Yes. |
| 4 | No. Findings 1 and 2 decide which places and keyframes are stored, so they come first. Finding 4 needs the user; 5 and 6 need a sentence each. |

## Round 2's findings

Read after everything above was written. Nothing was changed because of it; only some line numbers were corrected.

| Finding of round 2 | Answered now? |
|---|---|
| B1 Only the soft edge or "invert" of a moving mask | Yes: `areas` may be left out; inverting with `searched` is `mask_is_searched` |
| B2 The shots layer isn't a list of cuts | Yes: `detect_cuts`, stored in the layer, with a test of 25 s. At the cut itself findings 1, 2 and 7 remain. |
| B3 Clips without a face | Yes, decided by the user and written down. Finding 11 is a consequence that isn't named, and finding 5 one of using `faces`. |
| S1 The blur at the end of the list | Yes: at the beginning, with a test with `mirror` |
| S2 Dissolves at the ends of a file | Yes, with tests |
| S3 What the tools know about the file | Yes |
| S4 Ellipses of large faces | Yes |
| S5 Face ids in several files | Yes: refused |
| S6 `searched` hidden from the model | Yes. But now the model can't tell that an effect is the one on the faces (finding 6). |
| S7 Several clips selected | Yes in its rules; where the window gets this from isn't said (finding 8), and removing has a new gap (finding 4) |
| S8 The agent can't see an amount's keyframes | Yes |
| S9 Whole numbers in the window | Yes |
| S10 Two easings for one keyframe | Yes |
| S11 Following does nothing | Yes, decided by the user |
| M1 Limits of the curves | Yes, inside `value_at` |
| M2 Place of width 0 | Yes, with a test |
| M3 `faces_not_searched` | Yes |
| M4 Times of the pictures | In part: `start_time=0` is there, but the pictures are still up to 100 ms late (finding 2) |
| M5 What the clip has already | Yes |
| M6, M7, M8 | Yes |
| M9 Plan 31 | Yes: §4.3 there says that it is accepted |
| M10 Stills | Yes |
