# Goldfish review of plan 24, round 3

**Reviewed:** working-tree file `plans/24-pictures-and-shapes.md`, git blob `8980088d2ccc96f224fe8597abd9c2b6a3f474b9`, on commit `c65b96d` with the uncommitted changes of plan 23, 2027-01-01. Fresh session; rounds 1 and 2 were read only after my own findings were fixed.
**Scope:** the whole plan. The app was not built and no test was run.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

## Verdict: changes needed

The two blocking findings are small and both concern shapes in the window (step 4). Steps 1 to 3 can start now.

| Step | Could I start now? | Findings |
|---|---|---|
| 1 Stills: media, project file, drawing, export | yes | none |
| 2 Stills in the window and for the agent | yes | minor 5 |
| 3 Shapes: document, operations, drawing | yes | minor 3, 4 |
| 4 Shapes in the window and for the agent | no | blocking 1, 2; minor 4 |

## 1. Comprehension

- **A picture is media.**
  - ImageIO reads it. The asset has `is_still`, a pretended length of ten hours, and `transparent_permille`, which is counted from the pixels and not taken from the alpha flag.
  - Its clips are ordinary clips. Their range starts at 18 000 000 ms, so they can grow both ways. They last 5 s by default and at most 5 hours, and have no speed.
  - In a dissolve, and on upper tracks in the check for likely mistakes, a picture with at most 1 % transparent pixels counts as opaque. The preview stops looking for lower layers only at 0.
- **A shape** is one of five kinds in a second list, `OverlayTrack.shapes`.
  - It lies below the texts of its track. Three operations follow the text ones.
  - Sizes, places and the outline are decimals. Keyframes are whole numbers for opacity, scale, x and y.
  - `reveal` makes a progress bar, and `new_track_below` puts a background under everything.
- **Drawing:** stills get a mipmapped texture, a shader of their own and an early upload. Shapes get one shader with a distance formula. Preview and export share both.
- **The agent** sees "picture" with the range 0 to 5000, which `add_clip` takes as it is.
- **Left out:** transparent video, SVG, Lottie, stickers, drawing by hand.

**Questions from the documents alone**
- Steps 1 to 3: none.
- Step 4: how does the window show and set decimals, and which block does a click hit when a shape and a text overlap in one row? Phase 2 turned both into findings 1 and 2.

## 2. Blocking findings

I had both before reading the earlier rounds.

### 1. The window rounds every decimal of a shape (§4.5, §4.8)

**Evidence**
- `EditorSession`'s `generic()` turns every number from QML into a whole one: "All numbers in documents are whole" (`src/app/editor/editor_session.cpp`, `std::llround` at the end of `generic`). `changeText` and `changeClip` go through it, and `changeShape(QVariantMap)` would too.
- `ValueSlider` shows `Math.round(value)`, refuses a typed number that fails `Number.isInteger`, and commits `Math.round(value)` from the slider (`src/app/qml/controls/ValueSlider.qml`, `show`, `onEditingFinished`, `onPressedChanged`).
- The plan names only `check_params` as a place that knows just whole numbers.

**What goes wrong**
- The plan's own progress bar has height 1.5 and y 49.25. The inspector shows 2 and 49.
- Typing 1.5 is refused.
- `onEditingFinished` commits the shown number if it differs from the value. So pressing Return in the untouched height field stores 2.
- If only the field is repaired, `generic` still stores 2, without any error.

**Suggested wording for §4.8**
> "Decimals in the window: `ValueSlider` gets `decimals` (0 as today). With 2 it shows and accepts up to two places and doesn't round, and it commits only if the number in the field was changed. `generic` in `editor_session.cpp` rounds every number today; it keeps a number that isn't whole as a decimal. Keyframe values stay whole. Test in `app_test.cpp`: `changeShape` with `height_percent` 1.5 stores 1.5."

If whole params should still refuse decimals more softly in the window, round where that control commits, not in `generic`.

### 2. A long shape makes the texts on its track unclickable (§4.8)

**Evidence**
- `hit_test` (`src/timeline/layout.cpp`) picks the item whose nearer edge is furthest from the pointer: `if (found && inside <= nearest) return`. This was made for two clips that touch.
- The plan says "Shapes and texts of one track may overlap". It puts bars as long as the project on the topmost overlay track, where titles also go.
- The mouse belongs to the whole track area, so nothing else can select the title.

**What goes wrong**
- Take a bar from 0 to 60 s and a title from 5 to 8 s on the same track. I calculated clicks at 5.1, 6.5 and 7.9 s: each one hits the bar. A drag there moves the bar.
- This would happen in every project with "Cinema bars" or a progress bar and a title on that track.
- The two bars lie exactly over each other in the row, so only one of them can ever be clicked.

**Suggested wording for §4.8**
> "`hit_test`: a text under the pointer wins over a shape. Among shapes the shorter one wins, and of equally long ones the one drawn on top. The blocks are drawn in the same order: long shapes at the back, texts in front. Test in `timeline_test.cpp`: a shape 0 to 60 s and a text 5 to 8 s; a click at 6.5 s hits the text."

For the two bars, either accept that the lower one is reached only by selecting several, or put each on a track of its own. The plan should say which.

## 3. Minor findings

I had all of these before reading the earlier rounds.

### 3. After a background, "the topmost overlay track" can be the one at the bottom (§4.6)

- **Evidence:** `overlay_track_for` takes the last overlay track that isn't the caption track, wherever it lies (`src/operations/support/common.cpp`). `EditorSession::addText` adds a track only if there is none at all.
- **Example:** the user deleted the "Text" track, or the project's only other overlay is the caption track. "Background" creates an overlay track under Main. The next arrow, cinema bars or title without `track_id` lands there and is hidden behind the video, without a message.
- **Why minor:** new projects start with a "Text" track on top (`empty_document`, `src/project/project.cpp`).
- **Fix:** "Without `track_id`, `add_shape` and `add_text` take the topmost overlay track **above the main track**. If there is none, `add_shape` makes one on top, `add_text` fails as today, and `addText` in the window makes one."

### 4. Four places are missing from the list in §4.5, and the last grep doesn't find them

`grep "items_of\|TextItem"` has no hit in these files:

| File | What happens if it is forgotten |
|---|---|
| `src/app/editor/timeline_controller.cpp` (`move`: `is_text ? text_drag : clip_drag`, from `Hit.is_text`) | Dragging a shape says "The clip is gone." |
| `src/agent/tools/project_tools.cpp` (`get_clips`: `is_text ? texts : clips`) | In a project with more than 60 items, shapes are listed as clips |
| `src/app/conversation/agent_controller.cpp` (an `if` chain over `DocumentChange::Item`) | A proposal lists an added shape only by its track's name |
| `src/app/qml/controls/ValueSlider.qml` (`several` adds only `clips` and `texts`) | Keyframe buttons show although several shapes are selected, and do nothing |

One more in a file the list does name: `track_view` in `read_tools.cpp` copies all fields of a track except `clips` and `items`. `shapes` must be left out too, or every shape appears twice in `get_project`.

**Fix:** add the four files to the list, and search for `is_text|DocumentChange::Item|item.texts` as well.

### 5. The window shows a still's times as five hours (§4.4)

- **Evidence:** the block on the timeline shows `source_in` and `source_out` (`item_rows` in `src/app/editor/models.cpp`). The inspector has fields for both (`src/app/qml/panels/InspectorPanel.qml:144-157`). The plan hides only the speed.
- **Example:** a photo reads "5:00:00–5:00:05". If the user types 0 in the "in" field, the clip becomes longer than five hours, or the edit is refused.
- **Fix:** "For a still, the block on the timeline shows no source times, and `InspectorPanel.qml` hides the fields for in and out."

## 4. Status of the earlier findings

Every finding of both rounds is resolved in the present text.

**Round 1**

| Finding | Status |
|---|---|
| 1 `is_still` in the indexer | resolved, §4.1 |
| 2 Reading upcoming stills ahead | resolved, §4.3 |
| 3 Dissolve to a transparent still | resolved, §4.2 |
| 4 Export memory | resolved, §4.3 |
| 5 Number types | resolved in the document and operations. The decimals it brought in don't get through the window: **finding 1 above** |
| 6 Removing the gradient | resolved, `"none"` |
| 7 Keyframe rules | resolved, §4.6 |
| 8 `delete_track` | resolved, §4.5 and §4.6 |
| 9 Snapping of a dropped still | resolved, §4.8 |
| 10 Drawing order | resolved, §4.5. The order for **clicking** is still open: finding 2 |
| 11 `fwidth` | resolved, §4.7 |
| 12 Ready-made shapes at the limits | resolved, §4.8 |
| 13 Tests that compare exactly | resolved, §4.9 |
| 14 `describe.cpp` | resolved, §4.5 |
| 15 Mipmaps | resolved, §4.3 |
| 16 Rule and field of the length limit | resolved, §4.2 |
| 17 Gaps in the tests | resolved, §4.9 |

**Round 2**

| Finding | Status |
|---|---|
| 1 Alpha isn't transparency | resolved: pixels are counted, 1 % is tolerated, confirmed in §6 |
| 2 `replace_clip` | resolved, with a worked example that is right |
| 3 Ranges from the search tools | resolved, §4.4 |
| 4 Early upload for effects | resolved, §4.3 |
| 5 Likely mistakes | resolved, §4.5 |
| 6 Commands on shapes | resolved by the table in §4.8 |
| 7 Measuring a slideshow | resolved, `--measure-stills` |
| 8 `limit()` with decimals | resolved, §4.5 |
| 9 What the buttons make | resolved, §4.8 |
| 10 Axes of reveal and gradient | resolved, §4.5 |
| 11 `notation.py` | resolved, §4.8 |
| 12 Logo in a long project | resolved by ten hours |
| 13 Stale numbers | resolved |

I found no other mistake brought in by a fix.

## 5. Checked

**Recalculated with a short script, all as the plan says**
- Rectangle 16 to 47, and 32 to 63 at x 25.
- Ellipse middle and corners.
- Gradient 1.99, 125.5, 253.0.
- Reveal at 31 and 32.
- Triangle, and arrow including its tip.
- Outline of 8 pixels (`d` is -4.5 and -31.5).
- The flat ellipse 100 × 5 has no line: cover is at least 0.90 in its two middle rows.
- Bars: 12.81 % at 16:9; 0.21 % at the sides at 2.40:1; none at 1920 × 804 (0.04 %).

**Recalculated by hand**
- Progress bar from 48.5 to 50 % below the middle.
- 125 permille for one pixel of eight.
- Bytes (0, 0, 128, 128).
- The `replace_clip` example: 18 000 000 to 18 002 000, keyframe at 18 001 000.
- The five-hour limit.

**Compiled and run outside the repo against the project's reflect-cpp**
- `rfl::Validator<double, rfl::Minimum<0.1>, …>` compiles.
- Its schema says `"type": "number"` with `"minimum": 0.1`.
- It reads `30` as 30.0 and refuses 0.05.

**Read in the code**
- The folder rules in `tests/layers_test.cpp` allow everything the plan asks for.
- The project file is at format 2, and `put_media` inserts by position.
- `prepare_upcoming`, `add_transition`, `with_effects`, `find_issues`, `delete_track`, `media_drop`, `new_clip` and `limit()` are as the plan describes them.
- The tool count is `+ 26`.
- `editor-cli` fills in missing fields of `AssetInfo`.
- A shape that follows `add_text` stays off the caption track.

## 6. Not checked

- No build, no test run, no look at the running window.
- ImageIO with real files, `qsb` with the `#include`, and whether changing `look.glsl` rebuilds both shaders. I took the plan's word for the first two.
- Speed and memory with large pictures, and the 1 % target of the slideshow.
- The prompt texts with a real model, and the new evaluation cases.
- Most QML files. I read the inspector only in part, and `ValueSlider` and `ClipBlock` in full.
