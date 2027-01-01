# 27: Transitions and time, goldfish round 2

| Field | Value |
|---|---|
| Reviewed | `plans/27-transitions-and-time.md`, working-tree file, git blob `3c197afd6f135c7a459cd3c57eea7d95e194d719` |
| Commit | `a387558`, with uncommitted changes in the working tree |
| Date | 2027-01-01 |
| Scope | Both parts, each step on its own |
| Reader | Fresh: no memory of the discussion. Round 1 was read only after the findings below were fixed. |
| Method | Spec, AGENTS.md chain, code. Expected values recalculated by hand or with a throwaway script. Nothing was built or run. |

## Verdict

| Part | Verdict |
|---|---|
| 1, transitions | **Passed.** Only minor points (13 to 15). |
| 2, speed that changes | **Changes needed.** 2 blocking, 10 should fix, 8 minor. All can be solved in the text; the design holds. |

## Comprehension

**Part 1.** Seventeen new transitions between two clips. For 14 of them both clips are drawn, with their own effects and at opacity 1, into a work picture each; a new shader `transition` multiplies each by its clip's opacity and mixes them by the progress `p`. The other three are made from what exists: `dip_to_color` is a coloured `SolidLayer`, `blur_dissolve` and `glitch_cut` are ordinary layers with one more effect. One table, `transition_kinds()`, drives document, operation, agent, window and drawing. Length and place stay as they are: centred on the cut. Order: document and rules (1a), drawing (1b), window, agent and measuring (1c).

**Part 2.** `Retime` can hold a list of points (moment of the clip, source time) with straight lines between. Ramps, reverse, freeze, loops and "forwards and back" are all such lists. One operation, `retime_clip`, makes them; `properties.*` is the only code that reads them. Such clips are silent. They are trimmed by timeline time (`new_start_ms`, `new_end_ms`) and can only get shorter. Keyframes stay at source times; on a clip that runs backwards they are turned around, and where the direction is mixed no new ones are possible. Playing backwards decodes stretches ahead of need and shows them in reverse; a loop uses two decoders in turn. Order: points and readers (2a), measure backwards (2b, may stop the plan), operation, trimming and keyframes (2c), playing and export (2d), window and agent (2e).

## Findings

### Blocking

**1. A clip that runs backwards can show a picture of the shot before its in point (§4.7, "Line goes down").**
"The one before the nearest" is right only where each step of the project is exactly one frame of the file. Otherwise, near the in point, the nearest frame is already the first one, and one before it lies outside the clip. `source_frame` only limits to the file (`src/playback/scene.cpp:45`), and the spec asks for no more.

| Clip, 60 fps project | First frame of the clip | Last frames shown backwards |
|---|---|---|
| 1000-2000, 25 fps file | 25 | …, 25, 25, **24** |
| 1000-2000, 24 fps file | 24 | …, 24, 24, **23** |
| 1033-2033, 30 fps file | 31 | …, 31, 31, **30** |
| 1000-2000, 60 fps file, 10 % | 60 | …, 60, **59, 59, 59, 59** |

60 fps is the usual project rate, and most phone footage has 24 to 30. After a cut in the file this is a flash of the previous shot, exactly what the rule is meant to prevent at the other end.
It is worse with a freeze: "the frame that the line before it would show there". On a reversed clip 1000-2000 with "freeze the last picture for 2 s", the line before goes down to 1000, so frame 59 stands for two seconds, also with a 60 fps file.
*Fix:* inside the clip, limit the frame for every clip with points to nearest(`source_in_ms`) … nearest(`source_out_ms`) − 1 (at least one frame). Before and after the clip, limit to the file as written. Add these rows to the tests, and one with a source range that doesn't start at 0.

**2. Which frame a piece of a freeze shows is not defined (§4.5 `piece`, §4.7 "Line stands still").**
`piece` may leave only a still line, as in the test "piece from 450 to 850". The frame rule then asks for the line before it or after it, and there is neither. The source range is "made 1 ms long", but not in which direction, and that decides the picture, because "at `source_out_ms` always the clip's last frame" applies:

- freeze at 400: range 400-401 gives frame 24, range 399-400 gives 23;
- freeze at the end, 1000: range 999-1000 gives 59, range 1000-1001 gives 60, a picture of the next shot.

So splitting a freeze can change the picture. The same happens at a freeze in a part that goes down: joined it shows nearest − 1, cut free it shows something else.
*Fix:* give one rule without neighbours, for example "a still line shows the nearest frame, limited as in finding 1", and say that the 1 ms lies *before* the time if that time was the clip's `source_out_ms`, else after it. Test: split the freeze at the end at 2000, both halves show 59; split the one at 400, both show 24.

### Should fix

**3. Nothing tells the decoder which round of a loop it is in (§4.7, "Loops").**
The rounds take turns under the clip's id and the id with `:again`. `Preview::current` and `ExactPictures::get` only see a `VideoLayer` (`src/engine/preview.cpp:134`, `src/export/export_video.cpp:38`), and that gets only `backwards`. In the export, `keep_only` gets only `video->clip_id` (`export_video.cpp:126`), so it closes the second decoder in every frame.
*Fix:* `VideoLayer` gets `int round` (number of jumps before this frame). Name the function that gives the next round's start, and say that only the *next* round is prepared: the one after it belongs to the decoder that is playing.

**4. `want_before` leaves open what makes it work (§4.7, step 2b).**
(a) `behind_us` is given for the export, not for the preview. (b) `PictureStore::trim` has only two ways (`src/engine/video/picture_store.cpp:56`): forward drops what is past, otherwise the farthest picture. Neither keeps "the pictures of that range" while the decoder passes through those before it. (c) A picture counts as exact only if the next one was decoded after it, unless the times are equal (`picture_store.cpp:24-29`). At the seam of two ranges that link can be missing; the export then waits 30 s and fails. (d) Step 2b measures with a test program, so `want_before` must exist by then, but the steps put "Playing" into 2d.
*Fix:* say that 2b builds `VideoSource::want_before` and its store rule; range = half the store; pictures outside the wanted range are dropped first; decoding goes one picture past the end of the range, so that the seam is linked.

**5. "Steeper than 1600 %" is not a safe sign of a jump (§4.7).**
Speeds up to 1600 are allowed and lengths are rounded. A clip with source 0-10007 at 1600 % lasts 625 ms, so its line has 1601.1 %. Reversed, the whole clip counts as a jump and shows picture 0 from start to end. This hits about 44 % of all lengths at this speed (counted for 1000 to 10999 ms).
*Fix:* a jump is a line of exactly 1 ms *and* steeper than 1600 %.

**6. A piece that begins or ends in the jump (§4.5, §4.7).**
Splitting "loop 2" at 1000 (frame 60, where the playhead lands) gives the right half the points (0, 1000), (1, 0), (1001, 1000). "Before the clip the first line goes on": with a dissolve into this half, its pictures before the cut follow the jump backwards and come from the end of the file. The half also counts as `mixed`, so it can't get keyframes although it only runs forwards.
*Fix:* `piece` leaves out a jump at its edge: the piece begins (or ends) with the point on the other side. Add this split to §4.9.

**7. `fit` often misses the length asked for (§4.6).** *Needs a decision.*
Whole percents are too coarse. By the rule in `check_properties` (`src/document/invariants.cpp:36`): 60 000 ms to fit 41 000 becomes 146 % and lasts **41 096**; 1000 ms to fit 9500 becomes 11 % and lasts **9091**. CUT-13, named under "Done when", is "fill a gap": the first overlaps the next clip, the second leaves a gap of 409 ms. The only test (400) fits by luck.
*Fix:* where the whole percent doesn't give exactly `duration_ms`, store the two points of one straight line. The price: after plan 25 such a clip would be silent by proposal 1, while one with a whole percent is heard. The user should choose between an exact length and sound.

**8. `copy_properties` goes around the rule for keyframes (§4.5).**
Its part `animation` writes keyframes straight into the targets, moved by the difference of the in points (`src/operations/edits/copy_properties.cpp`, `copy_animation`), and the window's "paste properties" uses it. So a loop or freeze can get new keyframes, which the user's decision excludes, and a clip that runs backwards gets them mirrored in time, also with `hold`. The plan doesn't name this operation.
*Fix:* `keyframes_need_one_direction` if the target is `mixed` and the source clip has an animation. Between clips of different direction, convert through `in_time_order`/`in_source_order`, or refuse.

**9. A piece that is plain again stays silent and fixed (§4.5).**
Only `retime_clip` turns a straight line back into a plain speed. Trim the freeze off the end of a clip, or split a frozen clip at 400 and 900: what remains is (0, 0), (400, 400), an ordinary clip at 100 %. But it still `has_time_map`, so it has no sound, no words in the log and no captions, and can't be pulled out, slipped or joined.
*Fix:* `piece` uses the same step into the plain form. Test: split the frozen clip at 400; the left half has no `retime`.

**10. The rule for going back to a plain speed is too strict or unclear (§4.6, Reverse).**
"Whose speed is a whole percent" is true for only half of the clips at 50, 75, 150, 200 and 300 %, because lengths are rounded (1001 ms at 300 % last 334 ms: 299.7 %). Taken literally, reversing those twice leaves points, against "Twice gives the clip as it was". If rounding is meant, the tolerance can turn 998 ms of 1000 ms source into 100 %, which makes the clip 2 ms longer.
*Fix:* "if `timeline_length(range, p)` is exactly the clip's length for p = the rounded speed, from 10 to 1600". Add a test with 1001 ms at 300 %.

**11. The prompt sends the model into a case that then fails (§4.8).**
Evaluation H2, "Slow the moment around 0:12 to half speed", requires `speed_percent == 50` on the clip with the moment (`evals/eval_footage.py:601-604`). The new sentence "'slow down at the moment X' is a ramp with four points" leads to `points`, where that is 100. It also contradicts "Part of a clip: split around it, then set the property" in `system_v4.md`.
*Fix:* say when a ramp is meant ("smoothly", "ramp", "ease into") and when split and a constant speed; or let H2 accept both, as is done for `check_flash`.

**12. Two more places of trimming are not named (§4.5, §4.8).**
The inspector has the fields "Source in" and "Source out", which send `source_in_ms`/`source_out_ms` (`src/app/qml/panels/InspectorPanel.qml:145-160`, `EditorSession::trimClip`). On clips with points every entry is refused with a message that names params of a tool. And `describe_operation` builds its sentence only from those two params (`src/operations/describe.cpp:196-202`), so each new trim reads "Trimmed a clip ()" in the history and in the review card.
*Fix:* make the two fields read-only for clips with points. Give `trim_clip` with the new params a sentence of its own.

### Minor

**Part 1**

13. **§4.1 `film_dissolve` where only one picture is.** After dividing by opacity the missing picture is black, so a 4:3 clip next to a 16:9 one makes the sides darker than a dissolve would (0.37 instead of 0.5 of the colour in the middle). Weight the linear colours by opacity: `((1−p)·a_A·A^2.4 + p·a_B·B^2.4) / a`.
14. **§4.4 window.** Params left out get their usual values, and the length field sends only type and length today (`ClipProperties.qml`, end). Say that a change of length, angle, colour or curve sends all present settings, and a change of type only the length. Otherwise a new length resets the angle, or a new type is refused with `setting_not_available`.
15. **§4.4 test "two small pictures".** "Black outside both" and "the clip below shows through" can't both hold for one frame. Write two rows. Also, §4.1 doesn't say how the value noise blends between its grid points (linear or smooth).

**Part 2**

16. **§4.7 "the frame's exact time".** Today time counts from the clip's *first frame*, so that it shows the in point (`scene.cpp:39-42`, DECISIONS 018). Say that this stays; clips don't always start on a frame.
17. **§4.5 stored `hold` on a reversed clip.** `setKeyframe` sends the curve of a present keyframe again (`editor_session.cpp:711-719`). With a stored `hold` that is refused, so the slider fails on that keyframe. Say what `in_time_order` gives for `hold`, and that the round trip of mode `add` keeps it.
18. **§4.5 `timeline_range`.** It can't be built from `timeline_at` of both ends. For the points (0, 600), (400, 1000), (1400, 0) the range 500-700 is seen first at 0-100; the two ends give 100-900. Add this as a test.
19. **§4.5 window drags.** Say that the new edge is kept at least one frame from the other one. Today's `least` in `trim_to` does that (`drag.cpp:75`); otherwise a fast drag is refused as `too_short` or `outside_clip` instead of stopping.
20. **§4.7 memory.** "For clips with points" gives 40 pictures also to ramps and loops that only run forwards, and a loop has two decoders: 1 GB of 4K at 8 bits, 2 GB at 10. Limit it to clips that have a line going down, and name the double amount.
21. **§4.6, §4.8 setting a speed.** `set_speed`, `fit` and `normal` turn a reversed clip forwards again without a word. "Backwards at half speed" therefore works only in the order speed, then `reverse`. Put that into the prompt or the tool's description.
22. **§4.8 wording.** "Ramps with 3 points" lists two with only two values (100 → 300, 100 → 40). For `speeds` in the view, say what a freeze and a part that goes backwards have (0, negative?), and that `at_ms` is a timeline time.
23. **§4.6 dead end.** "Set it to normal first" isn't possible for a piece of a freeze: its source range is 1 ms, so `normal` gives `too_short`. The message should allow for that.

## Claims and numbers that were checked

- **Right:** 17 types, 14 with shader code. All rows of the drawing table (film dissolve 172, 100, 100; dissolve 166, 90, 90). All rows of the table in §4.9, including the pieces, the roll and the splits. The keyframe example (112.5; stored (200, 150, `ease_out`), (800, 100, `linear`)). The frame sequences of §4.9 for a 60 fps file that starts at 0. 40 and 135 decoded pictures per step; 500 MB and 1 GB.
- **Right about the code:** the two places that fill a picture, `new_pipeline` and its two files, `trim_to`, `goes_on`, `speech_on`, `badge`, `check_properties`, `shown_parts`, the sentence of `outside_clip`, the older version's behaviour with `points`, `SourcePool::get`, the two tests that count tools.
- **Not checked:** speeds of decoding, and how the transitions look.

## Readiness per step

| Step | Ready? | What blocks it |
|---|---|---|
| 1a | Yes | – |
| 1b | Yes | Take in 13 |
| 1c | Yes | Take in 14 and 15 |
| 2a | No | 2 (side of the 1 ms), 6, 9; 10 for the plain form |
| 2b | No | 4: `want_before` and its store rule must be described and belong to this step. The clips and the bar are clear. |
| 2c | No | 7 (decision), 8, 10 |
| 2d | No | 1, 2, 3, 5 |
| 2e | Nearly | 11, 12 |

## The user's decisions and the proposals of §6

- **Trimming (decided):** carried out correctly by the two params. Missing: the inspector's fields (12).
- **Keyframes (decided):** carried out correctly in `set_keyframes`. The hole is `copy_properties` (8). A consequence to know: a zoom on a frozen picture has to be made before the freeze and then stands still with it.

| Proposal | Clear enough to decide? |
|---|---|
| 1, silent | Yes. Say also that it reaches `fit` (7) and, unless 9 is fixed, clips whose freeze was cut off. |
| 2, centred | Yes |
| 3, these 17, 500 ms | Yes. The prompt's 300 to 400 ms for push and whip, and 200 to 300 for a flash, are advice to the agent, not other usual lengths. |
| 4, part 1 first | Yes; the parts don't depend on each other. |

## Round 1's findings: does the plan answer them now?

Read after the findings above were fixed; none was changed because of it.

| Finding | Answered? |
|---|---|
| B1 wrong first picture backwards, freeze at the end | **Partly.** Right at the out point and for 60 fps files. The fix it proposed causes finding 1 at the in point. |
| B2 trimming in the window | Yes: `new_start_ms`, `new_end_ms`, `trim_to`, cases. Left: the inspector's fields and the sentence in the history (12), limits of a drag (19). |
| S1 `flash` in prompt and evaluation | Yes. The same kind of conflict is new for ramps and H2 (11). |
| S2 missing file | Yes |
| S3 opacity before effects | Yes, with a test |
| S4 places that list types | Yes, all six |
| S5 keyframes backwards | Yes for `set_keyframes`, the view and the window. Left: `copy_properties` (8), stored `hold` (17). |
| S6 cutting inside a freeze | Yes for the document's rule. Left: which picture is shown (2). |
| S7 constant speed reversed twice | **Partly:** the rule is there, but too strict for rounded lengths (10). |
| S8 places that compare with 100 | Yes, all four and `is_speed_heard` |
| S9 `roll_slip_slide` | Yes, with a case for a roll |
| S10 decoding backwards | **Mostly:** pool, number of pictures, `prepare_upcoming`, freeze and export are there. Left: the preview's range and the rule of the store (4). |
| S11 loops | **Mostly:** two decoders, a rule for the jump and a measurement. Left: how the round is known (3), the sign of a jump (5), pieces cut at a jump (6). |
| S12 ramps with equal moments | Yes |
| S13 order of shots | Yes. One trap is left in `timeline_range` (18). |
| M1 to M5 | Yes |
| M6 to M10 | Yes |
