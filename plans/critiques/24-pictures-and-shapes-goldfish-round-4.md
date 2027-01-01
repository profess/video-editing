# Goldfish review of plan 24, round 4

**Reviewed:** working-tree file `plans/24-pictures-and-shapes.md`, git blob `aeac3ffbc6eaccad5cf81a6bd1f5d1a820c315f5`, on commit `094230e` with the uncommitted changes of other work, 2027-01-01. Fresh session. I read round 3 only after my own findings were fixed.

**Scope:** the passages changed since round 3:
- section 2 point 1, section 3, and 4.1 (`AssetInfo`, indexing)
- all of 4.2, and 4.4
- 4.5 (list of places, likely mistakes) and 4.6 (which track)
- 4.8 (decimals, clicking, commands) and 4.9

I read the rest only to understand it. The app was not built and no test was run.

**Status of the findings:** both are worked into the plan as suggested.

## Verdict: passed

There are no blocking findings. The new rule for the length of stills is consistent, its numbers are right, and it can be carried out where the plan says. The two minor findings can be fixed with one sentence each.

| Step | Could I start now? | Questions I would have to ask | Findings |
|---|---|---|---|
| 1 Stills: media, project file, drawing, export | yes | none | none |
| 2 Stills in the window and for the agent | yes | none | none |
| 3 Shapes: document, operations, drawing | yes | none | minor 2 |
| 4 Shapes in the window and for the agent | yes | none | minor 1 |

## 1. Comprehension

- **Length of a still.**
  - A still has a natural length of 5 s. That is used for a clip without an end, for a drop, and for search results.
  - Its clips have no edges. Source times may be negative or above 5000, because every moment looks the same.
  - Splitting, joining, trimming and keyframes stay as they are for videos.
- **One function holds the limits.**
  - `source_limits` gives 0 to `duration_ms` for a video, and ±1000 days for a still. The large number only prevents overflow.
  - The places that compare with 0 and `duration_ms` ask it instead. `source_at` is calculated from the in point, because it cuts off at 0 today.
- **Replacing a clip with a still.** The clip keeps its length on the timeline and loses its speed. Its keyframes stay at their place on the timeline.
- **Index.** A still has one shot over the whole reach, so its description covers every clip of it. The search cuts a match to 0-5000, but works out `on_timeline` from the full limits.
- **Window and agent.** Source times are hidden in the window. The agent sees "picture" without a length, and a note about source times.
- **Likely mistakes.**
  - A still above the main track counts as a picture only if it is nearly opaque and at least at scale 100.
  - A shape counts only if it is a plain rectangle that fills the canvas.
- **Which track.** Without `track_id`, shapes and texts go to the topmost overlay track above the main one. If there is none, `add_shape` makes one and `add_text` is refused.
- **Clicking.** A text wins over a shape, and a shorter shape over a longer one. Clicking again on the only selected item goes to the next one under the pointer.
- **Decimals.** They survive `ValueSlider` and `generic`. Keyframes stay whole.

I found no contradiction between changed and unchanged passages that would mislead an implementer.

## 2. Blocking findings

None.

## 3. Minor findings

I had both before reading round 3.

### 1. An item reached by a second click can't be dragged (§4.8, "Clicking")

- **Evidence:**
  - `TimelineController::press` takes its item from `hit_test` (`src/app/editor/timeline_controller.cpp`).
  - `move` then selects `pressed_->id` and drags that one. The plan changes only `release`.
- **Example:**
  - The two cinema bars lie exactly over each other. The user clicks twice to select the lower one, then drags or trims it.
  - `hit_test` still gives the upper bar. The selection jumps back and the upper bar moves.
  - The lower one can only be changed in the inspector, or after the upper one is moved away.
- **Also unclear:** the sentence about the second click says "an item". The sentence before it says that between texts and on other tracks nothing changes. So it is open whether two overlapping texts take turns too.
- **Suggested wording:**
  > "This holds on overlay tracks, also between texts. `press` takes the only selected item if it is under the pointer, and otherwise the one that `hit_test` gives. So an item reached by a second click can be dragged and trimmed. Test: with two equal shapes, after a second click a drag moves the second one."

### 2. The message of `no_overlay_track` becomes wrong (§4.6, "Without `track_id`")

- **Evidence:** the message is "the project has no overlay track; call add_track(kind='overlay') first" (`src/operations/support/common.cpp:86-88`). The plan keeps the failure "as today".
- **Example:**
  - The only overlay track is the one for the background, below Main. The agent calls `add_text` and reads that there is no overlay track, although `get_project` shows one.
  - It may repeat the call with that track's id. This is accepted, and the title is hidden behind the video.
- **Suggested wording:**
  > "`add_text` fails with `no_overlay_track`; its message now says 'there is no overlay track above the main track; call add_track(kind='overlay') first'."

## 4. Status of earlier findings

All five findings of round 3 are resolved in the present text.

| Round 3 finding | Status |
|---|---|
| 1 The window rounds decimals (blocking) | Resolved, §4.8 and a test in §4.9. It names both places, `generic` and `ValueSlider`, and the case of Return in an untouched field. I looked through the calls from QML and found none that relies on the rounding in `generic`. |
| 2 Texts under a long shape can't be clicked (blocking) | Resolved, §4.8 and tests in §4.9. Both bars can now be selected. Dragging the lower one is still open: **minor 1**. |
| 3 The topmost overlay track can be the bottom one | Resolved, §4.6, with a test. The fix leaves an error message that no longer fits: **minor 2**. |
| 4 Missing places in the list of §4.5 | Resolved. All four files and `track_view` are named, and the last grep is wider. |
| 5 A still's times shown as five hours | Resolved by the new length, and by hiding the source times. |

**The later change (stills without edges)** brought in no mistake that I could find. It removes the large pretended times, and nothing of them is left outside section 3. The round 2 and 3 points that depended on the old length still hold: ranges from the search, a logo in a long project, and the `replace_clip` example.

## 5. Checked

### Places that assume 0 to `duration_ms`

I searched `src/` for every use of an asset's length, of source times, and of limits at 0.

- **Places to change:** the list in §4.2 is complete. They are `invariants.cpp`, `placement.cpp`, `trim_clip.cpp`, `replace_clip.cpp`, `roll_slip_slide.cpp`, `drag.cpp` and `source_at`.
- **Covered in §4.1 and §4.4:** `search.cpp`, `highlights.cpp`, `library_summary.cpp`, `models.cpp` and `indexer.cpp`.
- **Rightly left alone:**

| Place | Why |
|---|---|
| `fit_source` in `join_clips.cpp` | returns at once without a speed |
| `timeline_at`, `piece`, `shift_keyframes`, `copy_properties` | work with differences |
| `value_at` | compares times only |
| `source_frame` | clamps to 0 |
| `shake_at` | uses `floor` |
| time in `effect.frag` | works below 0 |
| `media_drop` | the natural length is what is wanted |
| `split_at_shots` | finds no cut inside one shot |
| `get_asset_footage` | reads 0-5000 |
| the cut-word check in `edit_issues.cpp` | a still has no words |
| `format_time` in C++ and Python | both handle negative times |

- `copy_properties` doesn't copy the speed, so a still can't get one that way.
- The Python models have no lower limit for `source_in_ms` or `at_ms`.

### Places that assume an overlay track holds only texts

- I ran the grep from §4.5. With its list, the grep finds every file that needs a change.
- No case in `tests/cases` and no fixture has an overlay track below the main one. So the new track rule changes no expected value there.

### Folder rules

`tests/layers_test.cpp` allows everything the changed parts need. `source_limits` and the constants are in `document`, which `operations`, `footage`, `timeline` and `analysis` may all include.

### Calculations

| What | Result |
|---|---|
| `source_at`, old against new formula | No difference in 1,000,000 random clips without negative times, speeds 24 to 400 % |
| `source_at` 1000 ms into -2000-5000 | -1000 (the old formula gives 0) |
| Split of -2000-5000 in the middle | 1500 |
| `replace_clip` at 200 %, 1000-5000, keyframe 3000 | source 0-2000, keyframe 1000 |
| 1000 days | 86,400,000,000 ms; the products stay far below the limit of 64 bits |
| Left edge pulled out by 2 s | -2000, in both orders of operations in `trim_to` |
| Transparent pixels, 1 of 8 | 125 permille |
| Red pixel at opacity 128 | (0, 0, 128, 128) |
| Rectangle 50 × 50, and at x 25 | 16 to 47; 32 to 63 |
| Gradient at x 0, 31, 63 | 2, 126, 253 |
| Reveal half way | x 31 full, x 32 nothing |
| Arrow at (62, 32) | 0.86 pixels inside, so fully white |
| Triangle, arrow body, outline of 8 pixels | as in the plan |
| Cinema bars at 16:9 | 12.81 % each |
| Progress bar, height 1.5 at y 49.25 | ends exactly at the lower edge |

The count `+ 26` in `tests/agent_test.cpp` is still right.

## 6. Not checked

- No build, no test run, no look at the running window.
- ImageIO with real files, the shaders, speed and memory, and the 1 % target of the slideshow.
- How a real model deals with negative source times, the prompt texts, and the new evaluation cases.
- §4.3, §4.7 and the unchanged parts of the other sections. I read them, but didn't compare all of them with the code again.
- I didn't compile the decimal validator again. I saw that reflect-cpp's `Minimum` takes any constant, and round 3 compiled it.
