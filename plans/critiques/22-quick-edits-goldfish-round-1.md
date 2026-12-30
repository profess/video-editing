# Goldfish review of plan 22, round 1

**Reviewed:** working-tree file `plans/22-quick-edits.md`, git blob `6201542fc201dee36d4a8fe9c8d5e38ff243cf93`, on commit `e497c9c`, 2026-12-30, by a fresh agent that got only the path of the plan and the review rules.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish review: plan 22, quick edits

Reviewed: `plans/22-quick-edits.md` at SHA-1 `68501d82…`, on commit `e497c9c`.

**Verdict: changes needed.** The design is sound. Seven rules would lead an implementer to build something wrong or have to ask. All can be fixed in the text without redesign.

| Step | Verdict |
|---|---|
| 1 Flip, disabled | Ready, with one minor correction (9) |
| 2 Operations, `overwrite` | Changes needed (1, 2, 3, 4) |
| 3 Agent | Changes needed (5; also 10) |
| 4 Window | Changes needed (6, 7; also 8) |
| 5 Waveforms, documents | Ready, with one minor correction (11) |

## Phase 1: documents only

### Comprehension
- **Goal:** the common edits missing from the app, each one undo step. Most also work through the agent.
- **Document:** only `flip_x`, `flip_y` and `disabled` on `Clip`, absent at the default. A disabled clip keeps its place but is neither seen nor heard.
- **Operations:** six new ones, plus `overwrite` on `add_clip` and `move_clip`.
  - Roll, slip and slide share one tool with a mode.
  - Copying is by id, so the clipboard holds no clips.
- **Drawing:** a flip negates the crop extent in `placement_of`, with no shader change. Preview and export follow from it.
- **Agent:** the operations, `split_at_shots` (gives `split_clip` requests), a short prompt part and three evaluation cases.
- **Window:** several items selected, commands with keys, ⌥ to overwrite, flip switches, waveforms from the loudness layer.
- **Order:** fields, operations, agent, window, waveforms and documents.
- **Left out:** ⌘X, transcript editing, voice-over, dragging on the preview, J-K-L, dragging several clips.

### Questions I would have to ask
- **Step 1:** none.
- **Step 2:**
  - What happens to a constant value when only `animation` is copied?
  - What if a slide goes before 0?
  - Does the "can be from … to …" range include the one-frame minimum?
- **Step 3:** Which of two close shot boundaries stays?
- **Step 4:**
  - What does "Paste properties" send for audio clips?
  - What does ripple delete do with clips selected on several tracks?
  - Is "the last selected one" the last clicked or the latest in time?
- **Step 5:** none.

## Findings

Each is marked P1 (visible from the documents) or P2 (found in the code).

### Blocking

**1. Repeated rolls and slides of a clip with a speed get refused as a bug (§4.2, P2).**
- Rounding `by * speed / 100` separately each time adds up. `check_properties` (`src/document/invariants.cpp`) allows an error of at most `100 + speed`.
- I simulated moving a start edge by 17 ms repeatedly. It fails at the 4th step at 50 % and the 5th at 150 %. "Slide by a frame" does exactly this.
- *Fix:* "For a clip with a `retime`, first set `duration_ms += change`. Then place the moved source edge so that the source range is `round(duration_ms * speed / 100)`, measured from the other edge." Add a case with ten slides by 17 ms next to a 50 % clip.

**2. `copy_properties` drops keyframes that shape the picture (§4.2, P1 and P2).**
- `value_at` interpolates towards the next keyframe. A zoom of 100 to 200 over 10 s, copied to a 5 s clip, would lose its second keyframe and stay at 100.
- Keyframes outside a clip are allowed, and trims leave them there (`src/document/AGENTS.md`).
- *Fix:* "All keyframes are kept, also those outside the target, as after a trim."

**3. `animation` without `place` or `sound` breaks an invariant (§4.2, P1 and P2).**
- The spec covers only the opposite direction. A target with a constant `scale_percent` that receives a scale animation would have both, which `check_animations` refuses.
- *Fix:* "A copied animation removes the target's constant value, as `set_keyframes` does." Move `clear_constant` from `set_keyframes.cpp` to `support/`.

**4. `slide` has no rule for a time before 0 (§4.2, P1 and P2).**
- Sliding the first clip at 0 by -500, with a neighbour only after it, gives a start of -500. That surfaces as an `InvariantViolation`, which means a bug.
- *Fix:* add a row: `negative_time`, field `by_ms`.

**5. The rule and the test for `split_at_shots` disagree (§4.4, §4.7, P1).**
- Shots start at 0, 2000, 2300 and 7000. The rule skips a boundary closer than `min_ms` to the *next* one, so 2000 goes and the splits are 7000 and **2300**. The test expects 7000 and **2000**.
- *Fix:* "Go through them in order of time and skip a boundary closer than `min_ms` to the clip's start or end or to the last one kept." The test is then right.
- Also say that `min_ms` counts as at least one frame. Otherwise `min_ms: 0` can make `split_clip` refuse the whole group with `too_short`.

**6. "Extend to the playhead" can't be one `trim_clip` for the start edge (§4.5, P2).**
- `trim_clip` keeps the timeline start and changes the length, so extending the start would move the *end*. `clip_drag` therefore sends `trim_clip` and `move_clip` together, in an order that depends on the direction (`src/timeline/drag.cpp`).
- *Fix:* "For the start edge, send the pair of `trim_clip` and `move_clip` that `clip_drag` makes without ripple; share that code."

**7. "Paste properties" always fails on audio clips (§4.2, §4.5, P1).**
- The command always sends `place` and `look`, which §4.2 refuses on an audio track with `property_not_applicable`.
- *Fix:* "If either the source or the selection is on audio tracks, the window sends only `sound`, and `animation` if only the volume is animated. A selection with both kinds becomes two requests in one group."

### Minor

**8. Ripple delete of clips on two tracks blocks itself (§4.5, P2).** With a video and an audio clip selected at the same time, the first ripple finds the other clip in the gap and throws `ripple_blocked` (`ripple` in `src/operations/support/common.cpp`). *Fix:* offer ripple delete only if all selected clips are on one track, or define a rule.

**9. Places that must know `disabled` are missing (§4.1, P2).**
- `get_beats` would still count switched-off music (`missing_reason` in `src/agent/tools/music_tools.cpp`).
- `view_frames` would show a disabled clip (`clip_at` in `src/agent/tools/frame_tools.cpp`).
- A missing file used only by a disabled clip would block the export (`src/app/background/export_controller.cpp`).
- *Fix:* add all three to §4.1.

**10. The evaluation baseline comes too late (§5, P2).** `tool_definitions` lists every registered operation (`src/agent/tools/tools.cpp`), so the agent gets the six tools in step 2. *Fix:* "before step 2 and after step 3". The tool count in `tests/agent_test.cpp:201` must also grow in both steps.

**11. The repaint signal for waveforms doesn't exist, and the unit is missing (§4.6, P2).** `MediaLibrary::put_footage` only refreshes its list and emits nothing. `loudness.windows` holds *tenths* of LUFS. *Fix:* "Add a signal `footageChanged(asset_id)`, emitted by `put_footage`", and "`lufs` = window / 10".

**12. The range in the message is wrong (§4.2, P1).** The example says "from -1000 to 6000". In the test setup, B falls below one frame above 4983. *Fix:* "The range counts all limits", with 4983 in the example, and say which rule wins if both apply.

**13. `join_clips` can overlap the next clip (§4.2, P1).** At 100 % the length is the source range. Joining across a 1 ms source gap makes the clip 1 ms longer, which can run into the next one. *Fix:* allow the 1 ms only with a `retime`; otherwise the source times must be equal. Also say that a gap of up to a frame between the clips closes.

**14. `copy_items` leaves cases open (§4.2, §4.5, P1).**
- Copies must be taken before the ripple moves their originals.
- If the earliest item is a text, nothing snaps to a clip edge. A clip pasted with it inside another clip then fails with `overlap` despite `make_room`.
- "The end of the last selected one" is ambiguous. *Fix:* use the latest end of the selection.

**15. The case tables can't check some rows (§4.7, P2).** `reject` compares only index, rule and field, not messages. Keyframes are shown at timeline times, so the slipped one looks unchanged. *Fix:* put message texts, the slipped keyframe and the exact split-and-join comparison in `tests/operations_test.cpp`.

**16. A decision is missing (§4.8, P2).** D-023 says to revisit when a third tool of this kind is wanted; `split_at_shots` is that tool. *Fix:* log it, and update the exception in `src/agent/AGENTS.md`.

**17. Lists with several selected (§2, §4.5, P1).** §2 says operations that take a list get all selected items. §4.5 says so only for `changeClip`. *Fix:* say whether `changeTransition` does too.

## Test values recalculated

**Correct:**
- Roll by 500, by -1000, by -1001 (refused), and by 500 at 200 %.
- Slip by 300 and by 4001 (B's range is -1000 to 4000).
- Slide by 500.
- Both copies, including the nearer edge at 4000.
- Replace by a 4000 ms file.
- Close gaps, with the text at 9500.
- Overwrite, with the right piece's source at 3000-6000.
- Split then join, read against `piece` and `mark_split`.
- Flip with 90° rotation: white at the bottom.
- The flip formula against `video.vert`.

**Wrong:** the splits for `split_at_shots` (5) and the upper limit 6000 in the example message (12).

## Claims about the code that hold
- `cut` is in `remove_ranges.cpp` and can be moved as described.
- `clip_before`, `new_clip`, `fades_of` and `ripple` behave as the spec says.
- `Project::footage` exists, and `app` may use it.
- Letter keys are already off while a text field has the focus.

## Not checked
- Nothing was built or run, and no model was called.
- The 1200-token estimate, the catalog's counts, and whether the new keys clash with macOS.
- Drawing speed of `QQuickPaintedItem` with many clips.
- Plan 21, apart from a search for how it touches these operations.
