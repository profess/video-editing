# Goldfish review of plan 22, round 2

**Reviewed:** working-tree file `plans/22-quick-edits.md`, git blob `14a15d58747f8bafef9847709056bb3deb1bfe8e`, on commit `af4b8ee`, 2026-12-30, by a fresh agent that read round 1 only after its own findings.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish round 2, plan 22: changes needed

I reviewed blob `14a15d58747f8bafef9847709056bb3deb1bfe8e` (working tree, on `af4b8ee`). Nothing was built or run in the repo; I read the code and checked the arithmetic with a small script outside the repo. Five findings block. All can be fixed in the text without a redesign, and the facts about plan 21 hold.

## 1. Comprehension

- The plan adds the everyday edits that are missing, each as one undo step. Most are also available to the agent.
- `Clip` gets three optional fields. The flips turn the source rectangle round at the end of `placement_of`. `disabled` keeps the clip's place, but it is neither seen nor heard.
- Six new operations: `roll_slip_slide`, `copy_items`, `replace_clip`, `close_gaps`, `join_clips`, `copy_properties`.
- Roll moves a cut. Slip changes which source part shows. Slide moves a clip while its neighbours adjust. With a speed, the length changes exactly and the source edge is derived from it.
- The clipboard holds ids, so paste and duplicate are `copy_items`. What was deleted can't be pasted.
- `add_clip` and `move_clip` get `overwrite`, which uses the `cut` function of `remove_ranges`, moved to `support/`.
- The agent gets `split_at_shots`, which records ordinary `split_clip` requests.
- The window can select several items. List operations get all of them; the others are sent as a group.
- With several clips selected, the effects panel sends only what changed, so the other clips keep their other effects.
- Waveforms are drawn from the loudness layer that already exists.

## 2. Blocking findings

**1. `copy_items` with `make_room` opens black holes in the main video (§4.2 step 2, §4.5 Paste and Duplicate).** Verified in code.
- The spec always moves everything from `to` on by the block's length, even for texts only or when the place is free. `ripple` moves every sync-locked track (`src/operations/support/common.cpp:138-171`), and `sync_lock` is true by default.
- *Example:* Main as in §4.7, title at 1000-3000, ⌘D. `to` is 3000 and the length 2000. B moves to 6000 and C to 11000, so Main is black from 4000 to 6000. Duplicating B-roll into free space does the same.
- `make_room` elsewhere moves clips only when the place is too small (`support/placement.cpp:63-66`).
- *Fix:* "If no copied clip would overlap another clip at `to`, nothing moves. Texts never need room. Otherwise ripple as described." The case "copy A to 6000" stays right. Add a case for a duplicated title.

**2. `join_clips` can produce an `InvariantViolation` (§4.2, "`retime.duration_ms` is the sum").** Calculated against `src/document/invariants.cpp:33-39`.
- Each piece's length is rounded on its own, and the sum keeps all the errors. The invariant allows only `100 + speed`.
- *Example, all cuts on frames at 60 fps:*
  - Split 0-4100 at 1017, 2050 and 3083, set all four pieces to 200 %, then join them.
  - The lengths are 509 + 517 + 517 + 509 = 2052 for 4100 ms of source. The error is 400; 300 is allowed.
- In the window the user sees an internal message. In an agent run, `ToolRunner::run` catches only `OperationError` (`src/agent/tool_runner.cpp:60-66`), so the whole run fails.
- *Fix:* "If the sum is further from the source range than the invariant allows, use `timeline_length` of the joined source range." The clip after it could then be up to a few ms away or overlapped, so say which. The alternative is to refuse with `cannot_join`. Add this case.

**3. Evaluation case 18 can't be passed (§4.4).** Verified.
- Every case runs on `start_project` (`evals/eval_agent.py`, `run_once`). There `c1` uses all 15 s of `a1`.
- "The first ends 500 ms later" needs source up to 15500, so the roll is refused with `source_range_invalid`.
- *Fix:* give `Case` a project of its own, for example with `a1` 20 s long and `c1` using 0-15 s. Say so in §4.4.

**4. After a drop with ⌥, the wrong clip is selected (§4.3 ids, §4.5).** Verified.
- §4.3 orders the ids as track, new clip, right piece. `TimelineController::dropMedia` selects `created_ids.back()` (`src/app/editor/timeline_controller.cpp`).
- *Example:* a file dropped into the middle of B selects the rest of B. Pressing Delete then removes the wrong clip.
- *Fix:* select the id after the track, if one was made. Add an app test.

**5. Q and W mostly fail on clips above Main (§4.5: "`trim_clip` with `ripple: true` on the selected clip").** Verified in `trim_clip.cpp` and `ripple`.
- *Example:* Main has one clip 0-10000, V2 has X 2000-6000 selected, and the playhead is at 3000. Q closes 5000-6000 and is refused with `ripple_blocked`. If Main has a cut there instead, its later clips can move.
- `ClipProperties.qml` avoids this for speed by turning ripple on only on the main track.
- *Fix:* ripple only for clips on the main track. For other clips, trim in place; for the start, that is the pair of requests from E.

## 3. Smaller findings

1. **`cut_range` with a dropped left piece (§4.3).** `cut` gives the right piece a new id and calls `mark_split(kept.back(), right)` whenever the clip starts before the range (`remove_ranges.cpp`).
   - Overwriting 5010-6000 on a clip 5000-9000 drops the 10 ms piece. `kept.back()` is then another clip, or the list is empty.
   - *Fix:* "If the left piece is dropped, the right one keeps the id, and nothing is marked as split."
2. **Duplicating a clip together with B-roll is refused (§4.2).**
   - Main is as in §4.7, X is on V2 at 1000-6000, and A and X are duplicated. `to` snaps from 6000 to 4000, X doesn't move, and its copy at 5000 overlaps it.
   - Only the first clip's track is considered. Decide whether to refuse or to look for an edge that is free on all tracks, and add a case.
3. **"By a frame" has no value (§4.5).** Steps of 17 ms drift: after 30 steps from 4000 the clip is at 4510 instead of 4500.
   - *Fix:* for slide, the next frame's time minus the present start. Give the ms for slip, and say that → is positive.
4. **More places read disabled clips (§4.1).** All verified:
   - `shown_parts` in `src/footage/search.cpp`: `on_timeline` of `search_footage`, which the prompt tells the agent to edit by.
   - `clip_starting` in `music_tools.cpp`: `starts_there`.
   - `Playback::update_note`: "file missing" for a clip that nobody sees.
   - `Preview::prepare_upcoming`: opens a decoder for nothing.
5. **40 % opacity in `ClipBlock.qml` has no effect (§4.5).** `TimelinePanel.qml` sets `opacity` on each `ClipBlock` and replaces it. Change it there.
6. **Waveforms get out of date (§4.6).** The only repaint named is `footageChanged`.
   - A slip changes neither start nor length, so no listed property changes. Repaint on `documentChanged` too.
   - During a drag the rows come from `drag_`, so `levels_of` must read that document as well.
7. **⌥ for library files (§4.5).** `media_drop` doesn't know ⇧, contrary to the spec; only `clip_drag` does.
   - The modifier must be passed through `LibraryPanel`, `EditorView`, `TimelinePanel` and `TimelineController::dragMedia`.
   - The right piece of a cut clip gets a `preview…` id, so it is drawn as a new clip during the drag.
8. **Joining two selected halves is refused (§2 point 4, §4.5).** All selected clips go to `join_clips`, and the first has nothing to join with. *Fix:* the window leaves out the first of each touching run. `changeTransition` has the same problem when the track's first clip is selected.
9. **`replace_clip` refuses valid slow clips (§4.2).** `new_clip` checks the source length against one frame. A clip at 10 % that lasts 160 ms has 16 ms of source and gets `too_short`. Check the timeline length instead.
10. **History text for flips and `disabled` (§4.1).** `describe_properties` knows only the names in `property_names()`. Without new entries it writes "Changed  of a clip". Name `describe.cpp` in §4.1.
11. **The case "copy A to 12000" can't fail (§4.7).** A is the first clip and has no transition to lose. Copy B with a dissolve instead.
12. **Small cases left open.** None stops the work:
    - Q and W when the selected clip isn't under the playhead.
    - ⇧-click on another track.
    - Whether paste does the rest if only some items are gone.
    - The title and the text controls when texts, or clips and texts, are selected.
    - The rule and field for an unknown id in `copy_items`.

## 4. Round-1 findings

All 17 are worked in. Two are only partly resolved:
- **9** (places that must know `disabled`): the three named places are in; smaller finding 4 lists four more.
- **14** (`copy_items`): its three points are fixed; smaller finding 2 is a remaining case of `overlap` despite `make_room`.

## 5. Values checked

- **§4.7 operation table:** every row is right.
  - The roll limits are -1000 and 4983.
  - Ten rolls at 50 % give 4170-9000 and source 1085-3500. Rounding each change separately fails at step 4.
  - The 200 % roll gives source 2000-6000 and length 2000.
  - The closed gaps put the text at 9500.
- **Other tests:** right are the splits at 7000 and 2000, white at the bottom after `flip_x` and 90°, and `flip_x` with `invert`.
- **Waveform:** -60 gives 0 and -6 gives 1.
- **Tool counts:** 5 to 11, and 12 to 18 to 19, match `tests/operations_test.cpp:171-173` and `tests/agent_test.cpp:201`.
- **Evaluation baseline:** 15 of 16 cases, and case 11 at 0/5, match the report.
- **Wrong:** only evaluation case 18 (blocking 3).
- **Layers:** the plan needs no new entry in `tests/layers_test.cpp`.
- **`mirror` text:** the longer description stays under the test's limit.
- **Menu keys:** the pattern of `S` and `T` works for ⌘C and ⌘V: a `Key` that is off while `typing`, and a menu entry without a shortcut.

**Not checked:** the 1200-token estimate, clashes with macOS shortcuts, and drawing speed.

## 6. Readiness

| Step | Ready? |
|---|---|
| 1 Flip, disabled | Yes; add smaller 4 and 10 |
| 2 Operations, overwrite | No: blocking 1 and 2; also smaller 1, 2, 9 and 11 |
| 3 Agent | No: blocking 3 |
| 4 Window | No: blocking 4 and 5; also smaller 3, 5, 7, 8 and 12 |
| 5 Waveforms, documents | Yes; add smaller 6 |

After these changes, a review of §4.2, §4.3, the evaluation cases in §4.4, and §4.5 is enough.
