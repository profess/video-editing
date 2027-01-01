# Goldfish review of plan 27, round 4 (part 2)

## What was reviewed

| | |
|---|---|
| File | `plans/27-transitions-and-time.md`, working tree |
| Blob | `8c0bd89819f9c1720a063e20c3710d915e2a2764` |
| Commit | `a387558` (the plan itself has uncommitted changes) |
| Date | 2027-01-01 |
| Scope | Part 2 only: §4.5 to §4.9 with §4.7a, steps 2a to 2f. Part 1 wasn't reviewed again. |
| Reader | A fresh reader, without memory of the discussion. The findings were written down before round 3 was opened. |

Nothing was built and no test was run. The expected values of §4.9 were recalculated with a small program outside the repository. Another small program follows the rules of the sound stretcher literally.

## Verdict

**Changes needed.** Two blocking findings, four that should be fixed, seven minor ones. None needs a decision by the user. All are local: the design holds, and the two blocking ones each need a few sentences.

## Comprehension

**What it does.** A clip on a video track can change its speed smoothly, run backwards, stop at a picture, repeat, go forwards and back, or be fitted to an exact length. Its sound follows with the pitch kept.

**Main decisions**

- A changing speed is a list of points (time in the clip, time in the source) in `Retime`, with straight lines between. The length stays in `duration_ms`. Only `properties.*` understands the points.
- The millisecond with which a loop jumps back is marked with a stored `jump`. It is never guessed from the numbers.
- `speed_percent` next to points is a memory: only a clip turned around as a whole has one, so that turning it again gives back the same clip. `plain` turns points back into an ordinary clip where that is possible.
- One new operation, `retime_clip`, works out the points for seven modes. The model and the window never calculate.
- Such clips are trimmed by timeline time (`new_start_ms`, `new_end_ms`), can only get shorter, and are refused by slip, join and replace.
- Keyframes stay at source times. On a backwards clip they are turned around when read and written, and each stretch keeps its curve. A new `hold` is refused there; one that is already stored survives. Clips in `mixed` direction can't get new keyframes.
- A line that goes down shows the picture before the source time (`n − 1`), and inside the clip the picture is limited to the clip's own pictures.
- Backwards decoding goes step by step from key frames (`want_before`). Loops take turns with two decoders.
- Sound: grains of 40 ms, taken from where the points say and moved a little to fit. Lines outside 25 to 400 %, freezes and jumps are silent.

**Order:** 2a points and everything that reads a speed; 2b decoding backwards, measured, stop if it fails; 2c the operation, trimming, keyframes; 2d playing and exporting; 2e sound, listening first; 2f window and agent.

## Findings

### Blocking

**1. The waveform reads outside its memory for clips that run backwards or repeat (§4.5, "Places that take a speed of 100"; §4.8).**
`EditorSession::levels_of` draws the sound of a clip in the timeline. For each bar it takes the source times at the left and right edge with `source_at` and calls `std::max_element(begin + window(part), begin + window(part + 1) + 1)` (`src/app/editor/editor_session.cpp:296-304`). That needs rising source times. On a line that goes down, or over a jump, the right edge is the earlier one. As soon as a bar covers more than about 100 ms of source (a zoomed-out timeline), the end lies before the beginning and the search runs out of the vector. `ClipBlock.qml:63-64` shows the waveform for every clip whose file has sound, also silent ones.
*If followed literally:* the first reversed clip with an analysed sound can crash the window. The plan doesn't name the place, and the `grep` for `speed_percent|retime` in §5 doesn't find it, because it already goes through `source_at`.
*Fix:* add it to the table in §4.5: take the smaller and the larger of the two windows. Add a test: `levels_of` on a reversed clip gives the bars of the forward clip in opposite order, also with bars of 500 ms, and a loop gives them twice.

**2. A freeze in the middle can't keep its picture when it is cut, although a test demands it (§4.5 `piece`, §4.7 frames, §4.9 "A freeze at 400 and both halves of it: 24").**
The left half of the frozen clip split at 600 has the points (0, 0), (400, 400), (600, 400), as §4.9 says itself. So `source_out_ms` is 400, `last = n(400) − 1 = 23`, and "inside the clip the result is limited to `first` … `last`, for every clip with points". It shows **23**, not 24. Before the split the same moments show 24, and the right half shows 24 too.
No rule can give both expected values from the stored data: a clip 0-400 whose *last* picture is frozen for 200 ms has exactly the same points, and there 23 is right (as "the freeze at the end: 59 throughout").
*If followed literally:* the test fails, and whoever "repairs" the limit breaks the freeze at the end, which may then show a picture of the next shot.
*Fix:* keep the rule and change the claim and the test. The left half shows 23; only the right half, and pieces that lie wholly in the freeze and come from the unsplit clip, show 24. Say in `piece` that a cut inside a freeze may move the picture left of it by one frame. (The other way would be a new stored field, which isn't worth it.)

### Should fix

**3. A frozen last picture jumps to the next shot in the second half of a transition (§4.7, "Before and after the clip … limited to the file only").**
"Freeze the last picture" gives a last line that stands still at `source_out_ms`. Inside the clip the limit turns `n` into `n − 1`, for the example of §4.9 into 59. A transition is centred on the cut, so its second half shows the clip after its end (`src/playback/scene.cpp:134-145`). There only the limit of the file counts, and the same still line gives `n(1000)` = **60**.
*If followed literally:* freeze the last picture and dissolve into the next clip, which is a very usual edit: the still picture changes in the middle of the dissolve, at a hard cut in the file to the next shot. The same happens before the start of a reversed clip that begins with a freeze (120 instead of 119 for source 1000-2000).
*Fix:* a line that stands still keeps the limit `first` … `last` outside the clip too; only moving lines go on to the edge of the file. Add a test: the frozen clip 0-1000, frames after its end in a dissolve: 59.

**4. The stretcher clicks at the seam of most loops and turns (§4.7a, rules 1, 2 and 5).**
Grains lie on a fixed grid of 20 ms and the source is silent outside the clip's range. If the jump isn't on that grid, a grain that began before it runs past the out point and breaks off to zero in mid-sound, and the first grain of the next round starts just as hard. Worked out from the rules as written, with a tone of 440 Hz and `loop` 2, the largest step between samples at the seam, compared with that of the tone:

| Clip | Step at the seam |
|---|---|
| 1000 ms (the test) | 1.0 times |
| 1005 ms | 13.8 times |
| 1007 ms | 5.2 times |
| 1010 ms | 5.9 times |

"Forwards and back" has the same at the turn: 5.5 times at 1010 ms, where the sound should go on smoothly. The test "loop 2 of a tone has no sample step larger than twice that of the tone" passes only because 1000 is a multiple of 20.
*If followed literally:* the test is green and nearly every real loop clicks.
*Fix:* a grain that reaches over a jump or a turn is moved as far as needed to lie wholly inside the source range, and is fitted only within it. Tried in the same program: 1.0 times at every seam above, loop and turn. Use 1007 and 1010 ms in the test, and add "forwards and back". Say what happens if the whole clip is shorter than a grain. (At the very end of a clip a moved grain can also run out up to half a millisecond early; that is at a cut, so leave it out of the measurement.)

**5. `timeline_range` and `timeline_at` are wrong at single points and jumps (§4.5, the table).**
`timeline_range` starts at "the first line that touches the range". Three cases go wrong if that is taken literally:
- *Only one point touches.* A "forwards and back" clip split at a shot boundary, which `split_at_shots` does, leaves (0, 600), (400, 1000), (1400, 0). The shot 0-600 touches the first line only at its start, so its range is 0-0, and an empty range is dropped (`clip_range`, `src/footage/footage.cpp:40-47`). It is really seen at 800-1400.
- *The jump touches.* A loop split at 500 gives (0, 500), (500, 1000) with `jump`, (501, 0), (1501, 1000). The range 200-300 is first touched by the jump's own line, so it lasts 0 or 1 ms at 500. It is really seen at 701-801. `timeline_at(200)` has the same fault: the "first moment at which the line reaches it" is on the jump.
- *A freeze on a boundary.* Frozen at 400, with a cut in the file there, the shots 0-400 and 400-1000 both contain the freeze.

*If followed literally:* shots vanish from what the agent sees and from `split_at_shots`, and `search_footage` names wrong places.
*Fix:* both functions skip jumps. A range counts from its start up to but not including its end (the end is included only if it is `source_out_ms`), and a line that only touches it in one point doesn't count. Add the three cases to §4.9.

**6. Copying keyframes between two backwards clips puts them at the wrong end (§4.5, `copy_properties`: "Between two clips in the same direction as today").**
Today every keyframe is moved by the difference of the two `source_in_ms` (`src/operations/edits/copy_properties.cpp:39`), which lines up the clips' *starts*. On a backwards clip the in point is the *end*. Example: both backwards, source 0-1000 and 0-500, a zoom in the first 200 ms of the first clip (source 1000 to 800). It is copied to source 1000 to 800, outside the second clip, and nothing moves there.
*If followed literally:* "Paste properties" loses or cuts off animations whenever the lengths differ.
*Fix:* if both run backwards, move by the difference of `source_out_ms`. Add this example to the tests (expected: source 500 to 300).

### Minor

**7. "fit 2500: heard" depends on plan 25 (§4.6 "Both are heard", §4.9).** 10 000 ms at 400 % last exactly 2500, so it is stored as an ordinary 400 %. §4.7a says such clips stay silent until plan 25 is built, and today `is_silent` is true for them (`src/document/properties.cpp:32-34`). Say "heard if plan 25 is built", or use a length that stays points, such as 2501.

**8. `fit` and the remembered speed (§4.5 `plain`, §4.6).** `plain` prefers the speed the clip had before, if it is within the tolerance. `fit` says a whole percent is used only where it gives *exactly* the length. Source 0-1000 at 200 %, fitted to 501: the first rule gives 200 % with 501 ms, the second points. Say that only `reverse` and `piece` hand the earlier speed to `plain`, all other modes hand over 100.

**9. Reading forwards would also seek at every grain (§4.7a, `Mixer::Voice`).** Only backwards reading gets blocks that are kept. But grains overlap by half, and `SoundReader::read` seeks whenever it is asked for something before the end of its last read (`src/media/sound_reader.cpp:192`, `from < s.known_from`). So forwards needs the same store of samples. The measurement at the end would show it; one sentence saves the detour.

**10. Words on a pure freeze (§4.5 `words_are_heard`, §4.7 `map_to_timeline`).** With no moving line, "every line that moves is heard" is true, so a clip that only stands still has words. Its range is 1 ms long, and a word whose middle is there is listed for the freeze and again for the piece after it. Require at least one line that is heard.

**11. Very short slow ramps get still lines (§4.6, ramp).** Steps of 1 to 9 ms at 10 % can round to the same `source_ms`. Such a line stands still, so the clip counts as `mixed` and can have no keyframes or further ramps. Leave out points that repeat the source time as well as those that repeat the ms.

**12. The view for the agent (§4.8).** A ramp has 16 lines and the view at most 10 speeds, but how 16 become 10 isn't said (for example: join neighbours, and take the mean speed of each part). Which clips are `ramp` and which `custom` isn't said either; presumably `forwards` and `mixed`. The readable timeline text also shows only `speed_percent` (`src/document/notation.cpp:75`), so there a ramp looks like an ordinary clip; name it in the table of §4.5 or say that this is accepted.

**13. Copying from a `mixed` clip to one in a single direction (§4.5, `copy_properties`).** "Runs in the other direction than the source clip" doesn't say whether `mixed` is another direction than `forwards`. Say that both must have the same `direction` and it must not be `mixed`.

### Checked and right

- All other rows of the first table in §4.9: lengths, points, `source_at`, `timeline_at`, both round trips at 1600 %, 300 % and 200 %, the jumps of the short slow loop and of its reversal, the ranges of 1 ms, and the tolerance of `is_line_heard` at 24, 400 and 401 %.
- The frames of reversed clips at 24, 25 and 60 fps, at 10 % and at 1600 %, of the turn, of the loop, and of the freeze at the end. Only the freeze in the middle fails (finding 2).
- Keyframes: the value 112.5, and the list with a curve of every kind: `ease_in`, `hold`, `ease_out`, `linear`, unchanged after turning it twice.
- At 100 % the stretcher's output is its input. Grains on both sides of a freeze fade within 20 ms.
- The code named in the plan is there and does what the plan says: `check_properties`, `goes_on`, `badge`, `speech_on`, `shown_parts`, `trim_to`, `move_start` and `move_end`, `add_animations`, `setKeyframe`, `keep_only`, `SourcePool::get`, `PictureStore::trim` and `closest`, `split_at_shots`, `describe_operation`.

## Readiness

| Step | Could it start now? | What is missing |
|---|---|---|
| 2a Points | Yes, after small changes | 5 (the two functions), 10. Put 1 into its table of places. |
| 2b `want_before` | **Yes** | Nothing |
| 2c Operation, trimming, keyframes | No, until 1 is in | 1, because from this step on reversed clips exist and the window draws them; also 6, 8, 11, 13 |
| 2d Playing and exporting | No, until 2 is settled | 2; also 3 |
| 2e Sound | Yes, but it would click | 4; also 7, 9 |
| 2f Window and agent | Yes, once 1 is done | 12 |

## Round 3, finding by finding

Read after the findings above were fixed. None of them was changed because of it.

| Finding of round 3 | Answered now? |
|---|---|
| R3-1 `hold` and its neighbour's curve got lost when a list was turned around | **Yes.** Every stretch keeps its one curve, both helpers keep it with the stretch, and the list of round 3 is a test. Recalculated: nothing is lost but the last keyframe's curve, which has no meaning. When a `hold` is accepted is clear. |
| R3-2 Short slow loops weren't recognised as jumps | **Yes.** The stored `jump` settles it, also after reversing and trimming. Left over: `timeline_at` and `timeline_range` must skip jumps (finding 5). |
| R3-3 Turning twice didn't give back 1600 % | **Yes.** The remembered speed gives 1600 % again. Left over: which modes hand it on (finding 8). |
| R3-4 400 % fell silent through rounding | **Yes.** The tolerance and the remembered speed cover 1001 and 999 ms at 400 %, while 401 and 24 % stay silent. |
| R3-5 The test of a short ramp broke the shortest length | **Yes.** Now 34 ms of source give 17 ms, all points at different ms; 20 ms give `too_short`. |

## Limits of this review

The frames and the clicks come from small programs written from the text, not from the app. The crash in finding 1 follows from reading the code; it wasn't tried. How fast backwards decoding is, and how the sound is to the ear, can only be seen in steps 2b and 2e.

# Follow-up check

Plan blob `33e341e843f123fe508e6698f2c271928bbfe2f0`, 2027-01-01, same reader and rules. Checked: part 2, what changed since blob `8c0bd898…`.

## Verdict

**Changes needed, in step 2e only.** Nothing is blocking. All 13 findings are worked in, and 12 are closed. The rule against clicks (finding 4) is right for what it covers but too narrow: slowed clips still click. That is partly the fault of this review, see N1. Steps 2a to 2d and 2f pass. Nothing needs a decision by the user.

## The 13 findings

| Finding | Answered? |
|---|---|
| 1 Waveform | **Yes.** `levels_of` is in the table with the reason and the fix, and has a test. One detail of the test: N3. |
| 2 Cut freeze | **Yes.** The exception is described and accepted, and the test says 23 on the left, 24 on the right, 24 for further pieces there. Recalculated: right. Mirrored case: N2. |
| 3 Frozen last picture in a dissolve | **Yes.** Still lines keep the limit outside the clip. Recalculated: 59. |
| 4 Clicks | **In part.** At jumps and turns the rule works: the largest step is 1.0 times that of the tone for loop and "forwards and back" at 1000, 1005, 1007 and 1010 ms, also with a tone that isn't 0 at the edges. Elsewhere it isn't enough: N1. |
| 5 `timeline_range`, `timeline_at` | **Yes.** 0-600 gives 800-1400; 200-300 gives 701-801, `timeline_at` 200 gives 701; the frozen clip gives 0-400 and 400-1500; 500-700 is still 0-100. All right. Pieces of a freeze at the out point keep their shot. |
| 6 Copied keyframes | **Yes.** 1000 and 800 come to 500 and 300. |
| 7 `fit` and plan 25 | **Yes.** 2501 isn't what 400 % gives (2500), so it stays points at 399.8 % and is heard; 2494 is stored as 401 % and is silent. |
| 8 Remembered speed | **Yes.** Only `reverse` and `piece` hand it over. |
| 9 Reading forwards | **Yes.** Blocks are kept in both directions. |
| 10 Words on a freeze | **Yes.** |
| 11 Still lines in short ramps | **Yes.** The last point stays. The rows for 34 and 20 ms don't change. |
| 12 View for the agent | **Yes,** and the readable timeline is named too. One detail: N4. |
| 13 Copying from `mixed` | **Yes.** |

## New findings

### Should fix

**N1. Slowed clips still click close to their start or end (§4.7a, rule 5 and the test).**
The new rule moves only grains that lie partly beyond a jump or a turn in the *output*. At less than 100 % a grain reads more source than the line has left, so it runs over the edge of the source range while the clip still plays. Example: a clip at 50 %, the grain with its middle 20 ms before the end. Its middle in the source is 10 ms before the out point, so the source goes silent 10 ms before the clip ends, while the grain is still at half its strength.

Worked out from the rules as they now stand, source 0-1000, 440 Hz, the last millisecond left out. The tone starts in the middle of a wave. Largest step compared with that of the tone:

| Clip | Step | Where |
|---|---|---|
| 50 %, lasts 2000 | 16 times | 10 ms before the end |
| 40 %, lasts 2500 | 10 times | 11 ms before the end |
| 25 %, lasts 4000 | 13 times | 14 ms before the end |
| ramp 100 → 40 | 15 times | 13 ms before the end |
| any reversed clip | 16 times | the very first sample: the out point itself counts as outside |

Loops and "forwards and back" of slowed clips have it at their seams too. The tests don't show it: 440 Hz is exactly 0 at 0 and at 1000 ms, so breaking off there makes no step. The same tone was used for this review, which is why finding 4 missed it.
*If followed literally:* "Slow down" and a slow reversed clip end with a click, and all tests are green.
*Fix:* one rule instead of the one for jumps and turns: "A grain is moved as far as needed that every sample of it that is heard within the clip comes from inside the source range (from the in point up to, not including, the out point), and it is fitted only within that." What a grain holds before the clip's first and after its last sample doesn't count, so at 100 % the output stays the input. Tried in the same program: 1.0 times for 25, 40, 50, 80, 100, 200 and 300 %, forwards, reversed, loop and turn, for the ramp, and for the four lengths of finding 4. At 100 % nothing changes, and the last millisecond needn't be left out. In the test use a tone that isn't 0 at the edges (for example a phase of 1.3) and add 50 %, reversed, and the ramp 100 → 40.

### Minor

**N2. On a backwards clip the exception for a cut freeze is on the other side (§4.5, `piece`).** Reversed 0-1000, frozen at 500, cut in the freeze: the *right* part now begins with the freeze at its `source_out_ms`, so it shows 29 instead of 30; the left part keeps 30. Write "the part that has the freeze at its `source_out_ms`: the left one forwards, the right one backwards".

**N3. The test "`levels_of` … of a loop twice the same" (§4.9).** The second round starts 1 ms later, and `source_at` at the jump itself gives the end of the first round. So the bars of one call over the whole loop aren't the same twice: with bars of 500 ms the one from 1000 on covers the windows 4 to 10 instead of 0 to 5. Call it once for 0-1000 and once for 1001-2001.

**N4. Joined groups in the agent's view can hide a freeze or a turn (§4.8).** The groups only count lines. A ramp of 16 lines with a freeze in it has more than 10, so the freeze is joined with a moving neighbour and its 0 disappears. Where a group holds lines of both directions, which depends on how the rest of the division is spread, its mean is near 0, and the view calls that a freeze. Divide at each change of direction, at freezes and at jumps first, and join only within these parts; if there are more than 10 parts, show the first 10 and say how many there are.

## Readiness

| Step | Could it start now? |
|---|---|
| 2a | **Yes** (N2 and N3 on the way) |
| 2b | **Yes** |
| 2c | **Yes** |
| 2d | **Yes** |
| 2e | After N1. The rest of §4.7a is clear. |
| 2f | **Yes** (N4 on the way) |

No further full round is needed: once rule 5 and its test are changed as in N1, a look at that paragraph is enough.

# Last look

Plan blob `0601ca87b312b9401c2bc4613f5b0d35d0d16192`, 2027-01-01, same reader and rules. Checked: only the passages changed for N1 to N4, against the rest of part 2.

**Verdict for part 2: passed.** Nothing is open, and no new hole or contradiction was found in these passages. Steps 2a to 2f can all start, in the order of the table of steps.

| Finding | Answered? |
|---|---|
| N1 Clicks of slowed and reversed clips | **Yes.** Rule 5 is now one rule for all edges. Recalculated with the tone of the new test (phase 1.1): sources of 1000, 1005, 1007 and 1010 ms at 25, 50, 75, 100, 150 and 300 %, forwards, backwards, loop 2, and forwards and back. Also with a freeze at the end, and in the middle followed by the way back. The largest step is 1.00 times that of the tone, well under the limit of 1.5. |
| The addition to rule 2: for the last grain the last line goes on | **Right, and needed.** With it, 100 % gives back the input exactly for all four lengths. It doesn't work against rule 5, because what lies after the clip's end doesn't count there. If the last line is a freeze, the grain is silent anyway. |
| N2 Cut freeze on a backwards clip | **Yes.** "The part that has the freeze at its `source_out_ms`" is right in both directions; the test (left 30, right 29) is recalculated. |
| N3 `levels_of` of a loop | **Yes.** Each round is asked for by itself. |
| N4 Joined speeds in the view | **Yes.** Freezes, jumps and changes of direction divide first, so no group hides one. More than 10 parts are covered by `more`. |

As before, how the sound is to the ear (2e) and how fast backwards decoding is (2b) can only be seen while building. The plan has a step for both.
