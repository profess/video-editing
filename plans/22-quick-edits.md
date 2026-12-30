# 22: Quick edits

Stage B of the [editing catalog](editing-catalog.md#stages): edits that need no new foundation.

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | needs-retest |
| reviewed_revision | git blob `6201542fc201dee36d4a8fe9c8d5e38ff243cf93` (before the changes from the review) |
| review_evidence | [Round 1](critiques/22-quick-edits-goldfish-round-1.md), 2026-12-30: changes needed. All findings are worked in; no round has reviewed that. |
| blocked_by | The user confirms the proposals in §6. No other plan. |
| next_action | Goldfish round 2 on the changed passages |

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/footage`, `src/agent`, `src/timeline`, `src/app`, `tests` and `tests/cases`. All paths are from the repo root.

## 1. Problem

People who know another editor look for these edits first: duplicate, copy and paste, roll, slip, slide, replace, flip. None exists. Each is a small operation or a part of the window, and none needs new drawing or sound code.

**Done when** the edits in this table work in the window, those marked "agent" also through the agent, and each is one undo step:

| Edit | Catalog | How | Agent |
|---|---|---|---|
| Roll, slip, slide | CUT-18, 19, 20 | new operation `roll_slip_slide` | yes |
| Duplicate, copy, paste | CUT-27, 28 (without cut) | new operation `copy_items` | yes |
| Replace a clip's media | CUT-12 | new operation `replace_clip` | yes |
| Close gaps | CUT-32 | new operation `close_gaps` | yes |
| Join through edits | CUT-31 | new operation `join_clips` | yes |
| Give clips the properties of another | CUT-29 | new operation `copy_properties` | yes |
| Overwrite | CUT-11 | `overwrite` in `add_clip` and `move_clip` | yes |
| Flip | FRM-9 | `flip_x`, `flip_y` in `set_clip_properties` | yes |
| Switch a clip off | CUT-35 | `disabled` in `set_clip_properties` | yes |
| Split at every scene change | CUT-34 | new agent tool `split_at_shots` | yes |
| Select several clips and texts | – | window | – |
| Trim to the playhead, extend to the playhead, split every track | CUT-22, 23, 33 | window, with present operations | – |
| Waveforms on clips | AUD-9 | window, from the loudness layer | – |

**Not included,** because each is larger than all of these together or is a feature of its own: editing by deleting words of a transcript (SPK-5, 6), recording a voice-over (AUD-18), dragging pictures on the preview (FRM-27), J-K-L and precision trimming (CUT-24 to 26), match frame (STR-22, needs a source viewer), reused footage (STR-23), dragging several clips together (CUT-39), ripple trims on several tracks (CUT-21), anchor point and separate width and height (FRM-7, 8). Lift (CUT-10) already works for the agent with `remove_ranges` and `ripple: false`; the window has no way to mark a range.

## 2. Technical plan

1. **Six new operations.** Roll, slip and slide are one operation with a mode, because each new tool costs tokens in every request.
2. **Flip and disabled are clip properties** like those of plan 10: optional fields, absent at the default, set by `set_clip_properties`.
3. **The clipboard holds ids, not clips.** Pasting is `copy_items`, so there is one route for the window and the agent and no operation takes a whole clip as input. The price: what was deleted can't be pasted.
4. **The window learns to select several items.** Operations that take a list get all of them at once; for the others `EditorSession` sends a group.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Three operations for roll, slip and slide | About 400 more tokens per request, for edits that the agent seldom needs |
| An operation `paste_clips` that takes whole clips as JSON | The schema of `Clip` would go to the model with every request |
| "Cut" (⌘X) that removes at once and pastes later | The clip would no longer be in the document when it is pasted. Moving is done by dragging. |
| Overwrite as an operation of its own | It would repeat all params of `add_clip` and `move_clip` |
| Waveforms from a new analysis with finer peaks | The loudness layer has a value per 100 ms already. At the usual zoom that is a few pixels. Finer peaks can come later. |

## 4. Detailed implementation

Five steps, each a commit with its tests.

| Step | Content |
|---|---|
| 1 | `flip_x`, `flip_y`, `disabled` (§4.1); one run of `evals.eval_agent` before step 2, to compare with (§5) |
| 2 | The six operations and `overwrite` (§4.2, §4.3) |
| 3 | The agent: `split_at_shots`, prompt, evaluations (§4.4) |
| 4 | The window: several selected, menus, keys (§4.5) |
| 5 | Waveforms (§4.6), documents (§4.8) |

### 4.1 Flip and disabled

`Clip` gets three optional fields after `shake`: `flip_x`, `flip_y`, `disabled`, each `rfl::Description<"…", std::optional<bool>>` and absent instead of `false`. `properties.*` gets `is_flipped_x`, `is_flipped_y`, `is_disabled`.

- `has_video_properties` counts the flips but not `disabled`, which a clip on an audio track may have too.
- **Flip:** `placement_of` (`src/playback/placement.cpp`), as its last step: for `flip_x`, `left += across; across = -across`; the same for `flip_y` with `top` and `down`. The vertex shader already maps the picture with these four numbers, so no shader changes. The clip's rotation is applied after the flip: a flipped clip still turns clockwise.
- **Disabled:** `scene_at` and `audio_plan` skip the clip. `active_transition` returns nothing if one of the two clips is disabled. `map_to_timeline` skips it: nobody sees or hears it. It still takes up its place, so overlap checks, snapping and the project's length don't change. `find_issues` treats it as a gap for `no_picture` and skips it for the other rules. `missing_reason` (`src/agent/tools/music_tools.cpp`) doesn't count it as music that is there, `clip_at` (`src/agent/tools/frame_tools.cpp`) doesn't show it, and a missing file that only disabled clips use doesn't block the export (`src/app/background/export_controller.cpp`).
- `set_clip_properties` gets the three params. Flips on an audio track: `property_not_applicable`, as for the other picture properties. `properties_view.cpp` shows them if true.

### 4.2 The operations

All in `src/operations/edits/`, one file each, named after the operation. Checklist: `src/operations/AGENTS.md`, "Adding an operation". Locked tracks are refused with `track_locked`, as everywhere. Times are ms.

**`roll_slip_slide`**: `clip_id`, `mode` (`roll`, `slip`, `slide`), `by_ms` (not 0, may be negative).

"Touching" means what `clip_before` says: at most one frame apart.

| Mode | What changes | Positive `by_ms` |
|---|---|---|
| `roll` | the cut at the start of the clip: the end of the clip before and the start of this one | the cut comes later |
| `slip` | which part of the source is seen; place and length stay | a later part of the source |
| `slide` | the clip moves; the clip before gets longer, the one after shorter (or the other way round) | the clip comes later |

- `by_ms` is timeline time for `roll` and `slide`, source time for `slip`.
- A shared helper in the file moves one edge of a clip: `move_start(clip, by)` and `move_end(clip, by)`. Without a `retime` the source edge moves by `by`. With one, `duration_ms` changes by exactly `by`, and the source edge is then placed so that the source range is `divide(duration_ms * speed_percent, 100)`, measured from the edge that stays. Rounding only the change each time would add up: after four steps of 17 ms at 50 % the invariants refuse the clip. Animations keep their source times, as in a trim.
- `slip` adds `by_ms` to `source_in_ms`, `source_out_ms` and every keyframe's `at_ms`. So a zoom stays at the same moment of the timeline. `retime` stays.
- `slide` moves the clip itself without touching its source. With a neighbour on one side only, only that one is changed; the other side gets a gap or must be free.
- If both clips at a rolled cut don't touch: `no_clip_before`. The clip that is after a slid clip is the one that touches its end.

| Rule | When | Field |
|---|---|---|
| `source_range_invalid` | an edge would lie before 0 or after the end of the file. The message says how far it can go, with all limits counted, also that of `too_short`: "by_ms can be from -1000 to 4983" | `by_ms` |
| `negative_time` | `slide` to a start before 0 | `by_ms` |
| `too_short` (from `check_min_duration`) | a clip would be shorter than one frame. If this and `source_range_invalid` both apply, `source_range_invalid` | `by_ms` |
| `no_clip_before` | `roll` without a touching clip before | `clip_id` |
| `no_neighbours` (new) | `slide` with no touching clip on either side. Message: "use move_clip" | `clip_id` |
| `overlap` | `slide` into a clip that doesn't touch | `by_ms` |

**`copy_items`**: `item_ids` (1 to 100 clips and texts), `to_ms`, `make_room` (default false). Copies keep their distances and their tracks. The earliest start lands on `to_ms`.

1. Take copies of the items as they are now, before anything moves. Order them by track in the document, then by start. New ids are taken in this order.
2. With `make_room`: if `to_ms` lies inside a clip on the track of the earliest **clip** among the items (the first in the order of 1 if several are equal; without clips, `to_ms` stays), it becomes that clip's nearer edge, the start if equal. Then everything from there on moves right by the length of the block (from the earliest start to the latest end), with `ripple(document, op, <tracks of the items>, to, +length)`.
3. Add the copies. A clip that overlaps another: `overlap`, field `to_ms`.

A copy has all properties, effects and animations. `transition_in` is only copied if the clip before it is copied too and touches it; otherwise it would appear at a new neighbour. `description`: "Copies clips and texts to another time on their own tracks …; for a new part of a file use add_clip".

**`replace_clip`**: `clip_id`, `asset_id`, `source_in_ms` (default 0). The clip keeps its id, place, length and properties. The new source range is as long as the old one (`source_out_ms - source_in_ms`). Keyframes move by the difference between new and old `source_in_ms`. Checks through `new_clip` (unknown file, wrong kind of file); if the new file is too short: `source_range_invalid`, with the longest possible length in the message. Same file and same start: `nothing_to_change`.

**`close_gaps`**: `track_id` (default the main track), `start_ms` and `end_ms` (optional; the whole track without them). A gap is a time without a clip on this track, before the last clip, also before the first one. Those that lie wholly in the range are closed, the last first, each with `ripple(document, op, {track}, gap_end, -(gap length))`. So sync-locked tracks move along, and `ripple_blocked` comes with the usual advice. An overlay track: `track_kind_mismatch`. No gap: `nothing_to_change`.

**`join_clips`**: `clip_ids` (1 to 500): each is joined with the clip before it. They join if they touch, have the same file and speed, the source of one ends where the other begins (exactly; with a `retime` at most 1 ms apart, because of rounding), and everything else is equal except the fades and transition. The result keeps the id, start, `fade_in_ms` and `transition_in` of the first and the end and `fade_out_ms` of the second; `retime.duration_ms` is the sum, so a gap of up to a frame between them closes and the end moves left by it. Otherwise `cannot_join` (new), field `clip_ids.<i>`, with the reason in the message ("they come from different files"). Work through them in order of time, so that a chain of three becomes one.

**`copy_properties`**: `from_clip_id`, `clip_ids` (1 to 500), `parts` (at least one of `place`, `look`, `sound`, `animation`; also `effects` if [plan 21](completed/21-effect-list.md) is built).

| Part | Fields |
|---|---|
| `place` | opacity, scale, x, y, rotation, fit, flips |
| `look` | brightness, contrast, saturation, warmth, shake |
| `sound` | volume, muted, fades |
| `animation` | all animations, with times moved from the start of one source range to the start of the other. All keyframes stay, also those outside the target's range, as after a trim: the value at the target's end depends on the next one. An animated property loses its constant value on the target, as in `set_keyframes`; move `clear_constant` from there to `src/operations/support/`. |
| `effects` | the list |

A part is copied as a whole: what the first clip doesn't have, the others lose. If `place` or `sound` is copied without `animation`, animated properties of the target are left alone (a property can't have both). On a clip on an audio track only `sound` and the volume's animation are possible, otherwise `property_not_applicable`. Fades that don't fit are limited by `fades_of`, as after a trim. Speed is not a part, because it changes lengths.

### 4.3 `overwrite`

`add_clip` and `move_clip` get `overwrite` (default false): "Cut away what lies there on that track instead of failing." Together with `make_room`: `params_invalid`.

Move `cut` out of `remove_ranges.cpp` into `src/operations/support/cut_range.hpp/.cpp` as `cut_range(ProjectDocument&, Track&, Ms start, Ms end, const EditContext&, CreatedIds&)`. It gets one more rule: a piece shorter than one frame is dropped. `remove_ranges` never leaves one, so nothing changes for it. The new or moved clip is taken off the track first, then the range is cut, then the clip is put in. Ids: the track if one was made, the new clip, then the right piece of a clip that was cut in two. Nothing else moves.

### 4.4 The agent

- **`split_at_shots`** in `src/agent/tools/bulk_cuts.*`, next to `cut_silences`: params `clip_id`, `min_ms` (default 500). It gives one `split_clip` request per shot boundary inside the clip (shots from `map_to_timeline`), the last first, so that the left piece keeps the id. Going through the boundaries in order of time, one is skipped if it is closer than `min_ms` to the clip's start or end or to the last one kept. `min_ms` counts as at least one frame. At most 200; more: only the first 200 are done and `notes` says so. `BulkCut::ranges` counts the splits, `removed_ms` is 0. Without shots: no requests, and a note as in `cut_silences`. D-023 says to think again when a third tool of this kind is wanted: this is it. Log the answer (proposal: keep the pattern), and update the exception in `src/agent/AGENTS.md`.
- `src/agent/prompts/system_v4.md`, a short part "Small corrections": roll_slip_slide for a cut that comes too early or late when the total length must stay; copy_properties for "make the others look like this one"; replace_clip to swap the footage and keep the place; `disabled` to try without a clip.
- The six descriptions together stay under about 1200 tokens (4 characters each).
- `evals/support/document.py`: the three new fields. New cases in `evals/eval_agent.py`, with the next free numbers:

| Request | Passes if |
|---|---|
| "Mirror the second clip" | only the second clip has `flip_x`; nothing else changed |
| "The cut between the first and the second clip comes half a second too early, but keep the length" | the first ends 500 ms later, the second starts there, the project is as long as before |
| "Repeat the first clip at the end" | one more clip, the same source range as the first, at the old end; the others unchanged |

### 4.5 The window

**Several selected.** `EditorSession`:

- `Q_PROPERTY(QStringList selectedIds …)`. `selectedId` stays and is the one clicked last; `selection()` stays about that one and gets `count`. So all present bindings go on working.
- `select(id)` as now selects one. New: `toggleSelected(id)` (⌘-click) and `selectTo(id)` (⇧-click: every item on the same track between the last one and this one). Escape clears.
- After each edit, ids that are gone leave the selection. After `copy_items` the copies are selected.
- `deleteSelection` sends one group: `delete_clip` or `delete_text` for each, the last in time first. With ripple only if all selected items are on one track; otherwise the entry is off, because the first ripple would find the next clip in its gap and be refused with `ripple_blocked`.
- `changeClip`, `changeTransition` and `copy_properties` give all selected clips of the same track kind in `clip_ids`; of the present operations no other takes a list. With several selected, `InspectorPanel.qml` shows "3 clips" as the title, the values of the last one, and hides start, end and the text field.
- Drags and trims still act on the grabbed clip only.

**New commands,** each an `Q_INVOKABLE` of `EditorSession`, an entry in the menu Edit or Clip, and a line in `ShortcutsDialog.qml`. All are off while `proposed`.

| Command | Key | Operation |
|---|---|---|
| Copy, Paste | ⌘C, ⌘V | ids kept in the session; `copy_items` to the playhead, `make_room: true`. If some are gone: "The copied clip is no longer in the project." |
| Duplicate | ⌘D | `copy_items` to the latest end of all selected items, `make_room: true` |
| Paste properties | ⌥⌘V | `copy_properties` from the first copied clip to the selected ones: place, look, sound, animation (and effects). If the source or a target is on an audio track, for that target only `sound`, and `animation` if only the volume is animated in the source. A selection with both kinds becomes two requests in one group. |
| Trim the start / end to the playhead | Q / W | `trim_clip` with `ripple: true` on the selected clip, or on the main track's clip at the playhead |
| Extend to the playhead | E | the edge that is nearer to the playhead, without ripple. For the end: `trim_clip`. For the start: the pair of `trim_clip` and `move_clip`, in the right order, that `clip_drag` (`src/timeline/drag.cpp`) makes for a trim at the start, because `trim_clip` alone keeps the start and moves the end. Share that code. |
| Split all tracks | ⇧S | a group of `split_clip` for every clip under the playhead on unlocked tracks. Clips whose edge is less than a frame away are left out. |
| Roll here | R | `roll_slip_slide`, `roll` of the nearest cut on the selected clip's track to the playhead |
| Slip by a frame / ten | ⌥← ⌥→ / ⇧⌥← ⇧⌥→ | `slip` |
| Slide by a frame | ⌃⌥← ⌃⌥→ | `slide` |
| Replace with… | menu | a list of the project's files in an `AppMenu`; `replace_clip`, `source_in_ms` 0 |
| Join with the clip before | menu | `join_clips` |
| Close gaps | menu | `close_gaps` on the selected clip's track |
| Switch off / on | D | `disabled` |

Copy, paste and the letter keys must not act while a text field has the focus: follow how `S` and `T` do it now in `Main.qml`.

**Overwrite:** while a clip or a file is dragged, holding ⌥ drops with `overwrite`. `clip_drag` and `media_drop` (`src/timeline/`) get it next to the ⇧ they know and preview it through the real operation. The hint line in `TimelinePanel.qml` names it.

**Panel:** two `AppSwitch`es "Flip horizontally" and "Flip vertically" under the rotation in `ClipProperties.qml`. A disabled clip is drawn at 40 % opacity in `ClipBlock.qml`; `TrackModel` gets the role.

### 4.6 Waveforms

New `src/app/editor/waveform_item.*`: `WaveformItem`, a `QQuickPaintedItem` in `ClipBlock.qml`, for clips on audio tracks and for clips with sound on video tracks (there only over the lower third). Properties: `session`, `clipId`, `pxPerSecond`, `viewFrom` and `viewTo` (the visible part, so that a long clip at a large zoom isn't a texture of 100 000 pixels).

- Values: `loudness.windows` of the file through `source_at`, one bar per 2 pixels, the loudest window under it. A window holds tenths of LUFS: `lufs = window / 10`. Height `clamp((lufs + 60) / 54, 0, 1)` times the item's height: -60 LUFS and less is nothing, -6 is full.
- The clip's volume and fades don't change the picture. A muted, disabled or silent clip's bars are grey.
- `EditorSession` gives the values: `levels_of(clip_id, from_ms, to_ms, count) -> std::vector<float>`. The project has the layers (`Project::footage`), so `app` needs no new include of `footage/`.
- Without the layer nothing is drawn; `MediaLibrary` gets a signal `footageChanged(QString assetId)`, emitted by `put_footage`, which repaints; there is none today.

### 4.7 Tests

**`tests/cases/operations/`,** one file per operation. 60 fps, so one frame counts as 17 ms. Unless noted: file `a1` of 10 000 ms; A 0-4000 (source 0-4000), B 4000-9000 (source 1000-6000), C 9000-12000 (source 2000-5000), all on Main.

| Call | Result |
|---|---|
| roll B by 500 | A ends at 4500 (source 0-4500); B 4500-9000, source 1500-6000 |
| roll B by -1000 | A 0-3000; B 3000-9000, source 0-6000 |
| roll B by -1001 | `source_range_invalid`; the message says "from -1000 to 4983" |
| slide A by -500 | `negative_time` |
| B at 50 % (source 1000-3500, 4000-9000), rolled ten times by 17 | valid each time; B 4170-9000, source 1085-3500 |
| roll A | `no_clip_before` |
| slip B by 300 | B 4000-9000, source 1300-6300; a keyframe at 2000 is now at 2300 |
| slip B by 4001 | `source_range_invalid` |
| slide B by 500 | A 0-4500; B 4500-9500, source 1000-6000; C 9500-12000, source 2500-5000 |
| roll B by 500 with B at 200 % (source 1000-6000, 4000-6500) | B 4500-6500, source 2000-6000, `retime.duration_ms` 2000 |
| copy A to 12000 | a copy 12000-16000; its `transition_in` is absent |
| copy A to 6000 with `make_room` | inserted at 4000 (nearer to B's start); B 8000-13000 |
| replace B by a file of 4000 ms | `source_range_invalid`, "4000" in the message |
| close gaps with B at 5000 and C at 11000 | A, B and C as above again; a text at 11500 moves to 9500 |
| split B at 6000, then join | exactly the document from before the split |
| add with `overwrite` at 5000-6000 on Main | B 4000-5000, the new clip, the rest of B 6000-9000 with source 3000-6000 |

The case files compare neither messages nor source times of keyframes: put the texts of messages, the slipped keyframe and the exact comparison after split and join into `tests/operations_test.cpp`. The tests that count the tools (there and in `tests/agent_test.cpp`) grow in steps 2 and 3.

Also: a text under a closed gap that is on a track without sync lock, a locked neighbour, join of clips with different looks, `copy_properties` for every part and onto a clip that has animations, and that a refused edit changes nothing.

**`tests/playback_test.cpp`:** a disabled clip is in neither scene nor sound, and a dissolve into it is a hard cut. **`tests/drawing_test.cpp`:** a picture white on its left half is white on the right half with `flip_x`; with `flip_x` and 90° rotation it is white at the bottom. **Next to the tests of `cut_silences`:** shots starting at 0, 2000, 2300, 7000 in a clip 0-10000 give splits at 7000 and 2000. **`tests/window_test.cpp`:** ⌘-click two clips and delete them: one undo brings both back; duplicate selects the copy; keys do nothing while a text field has the focus. **`tests/timeline_test.cpp`:** the sentence for each new operation and rule.

**By hand:** each command in the window on a project with sound, a text and a locked track; waveforms on a clip of an hour while zooming.

Snapshot: `UPDATE_SNAPSHOTS=1 build/debug/document_tests`; only the three fields may be new in the schema.

### 4.8 Documents

- `plans/results/22-quick-edits.md`; `DECISIONS.md`: "The clipboard holds ids" and "Roll, slip and slide are one operation", next free numbers.
- AGENTS.md of the changed folders; the root's list of operations doesn't change.
- [editing-catalog.md](editing-catalog.md): "Now" for the edits in §1, the counts above, and CUT-10 becomes 🟡. The stage table there and [README.md](README.md). Then this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Six more tools make the agent worse at the old cases | Every registered operation is offered to the agent at once, so run `evals.eval_agent` before step 2 and after step 3 with the same model, 5 runs. If an old case falls below 4 of 5: offer `roll_slip_slide` and `join_clips` to the window only, which needs a flag in `OperationSpec` and a decision. |
| Changing several clips with one slider surprises the user | The title says how many. One undo takes it back. |
| Plan 21 changes `ClipProperties.qml` and `set_clip_properties`' neighbours at the same time | Different places. Whoever comes second merges and adds `effects` to `copy_properties`. |

## 6. Proposals to confirm

1. **No "cut" (⌘X):** what was deleted can't be pasted.
2. **Paste makes room** by moving later clips, instead of overwriting.
3. **The keys** Q, W, E, R, D and ⇧S.
4. **What is left out** (§1), above all editing by transcript and dragging on the preview. Both deserve a plan of their own.
