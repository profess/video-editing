# Goldfish review of plan 23, round 1

**Reviewed:** working-tree file `plans/23-rich-text-and-captions.md`, git blob `c302f2b7a1c25bdecc44dc61e7d046832b228375`, on commit `e497c9c`, 2026-12-30, by a fresh agent that got only the path of the plan and the review rules.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish review: plan 23, rich text and captions

## Verdict: changes needed

The design holds up and fits the code. All the hand-worked test values are right. But several rules would build the wrong thing or make an implementer stop and ask. All can be fixed in the text.

| Step | Verdict | Because of findings |
|---|---|---|
| 1 Style and drawing | changes needed | 4, 5, 10, 11, 12 |
| 2 Movements | changes needed (small) | 6, 13, 14 |
| 3 Document and operations | changes needed | 1, 6, 7, 15 |
| 4 `make_captions`, agent | changes needed | 2, 3, 16, 17, 18 |
| 5 Window, documents | changes needed | 8, 9 |

## Phase 1: comprehension

- **Goal:** styled and animated texts, and captions made from the transcript that can be corrected and restyled together. Old texts look the same.
- **Document:** `TextStyle` gets optional fields, absent at the usual value. `TextItem.words` holds word times from the text's start. `OverlayTrack.captions` marks at most one track.
- **Operations:** `add_captions`, `set_text_style`, `split_text`, `join_texts`, `replace_in_texts` and the read-only `find_texts`. `fit_words` keeps word times valid when a text changes.
- **Drawing:** `scene_at` works out the word being said and the movement. `paint_text` makes the image, and the GPU applies opacity, scale, rise and rotation. Preview and export share this.
- **Agent and window:** `plan_captions` groups words by fixed rules and returns ordinary operations. The `make_captions` tool and the dialog both use it, as one undo step. The agent sees a summary of the caption track.
- **Order:** style, movements, document and operations, agent, window.
- **Left out:** live captions, mixed styles in one text, templates, gradient, glow, speaker names, caption files, face avoidance.

**Questions I would have to ask**

- Step 1: How is `width_percent` removed again?
- Step 3: What happens to keyframes on split and join? What if the nearest word is the first? What if a text lies between the joined ones?
- Step 4: Which `style` does the summary show if captions differ? Do captions count towards the 60-item limit? How does the agent remove captions?
- Step 5: Should the timeline create only the visible blocks? How is a caption project measured?

## Findings: blocking

Findings 5 and 7 come from the documents alone (phase 1). The others were found or confirmed in the code (phase 2).

**1. New titles land on the caption track and are later deleted (§4.5).**
- Without a `track_id`, `add_text` uses the topmost overlay track (`src/operations/support/common.cpp`, `overlay_track_for`). `EditorSession::addText` passes none, and §4.5 puts the caption track on top.
- So after captions are made, "Add text" puts a title there. "Style all" restyles it, the agent's project view hides it, and the next `replace` deletes it.
- *Fix:* "`overlay_track_for` without an id skips the caption track. If there is no other overlay track: `no_overlay_track`." Add a case, and say what the window's button does then.

**2. The agent's project view is underspecified (§4.6).**
- Caption texts also reach the model through the `timeline` string (`read_tools.cpp`, `format_timeline`) and through the outline's `first_item` and `last_item` (`project_view.cpp`).
- `is_large` counts every text. Over 60 captions turn a small project into an outline without its clips, and `get_clips` stops at 100 items, captions included.
- The reason given is also inexact: projects over 60 items are already never sent whole.
- *Fix:* "Captions don't count in `is_large`. They are left out of `texts`, `timeline`, `first_item`/`last_item` and `get_clips`. `style` is that of the first caption." Test with 10 captions as well as 300, because the outline has no `timeline`.

**3. `highlight` with position `top` is off the screen (§4.6).**
- Top is 8 % of the height, and `y_percent` -15 makes it -7 %. At 1080×1920 the text starts at y = -134 with a size of 97 px.
- *Fix:* "`y_percent` is -15 at the bottom, 0 in the centre, 15 at the top."

**4. Rotated text is cut off (§4.2).**
- `paint_text` limits the image to the unrotated canvas (`ink &= … canvas`, `text_painter.cpp`). A 1500 px line on a 1080×1920 canvas, turned by 90°, would fit but loses its ends. §4.2 only says that the ink grows.
- *Fix:* "With a rotation, the ink is limited to a square around `middle` that covers the canvas at any angle."

**5. `width_percent` can't be taken away (§4.1).**
- Absent means no line breaks, but `null` in the patch leaves the field as it is, and 100 still breaks lines. Every look sets 80.
- *Fix:* let the patch take 0 for "no line breaks", stored as absent.

**6. The highlight is missing on the first frame of many captions (§4.4).**
- Items appear at the *rounded* frame (`scene.cpp`, `visible`), so the time since the start can be negative there, which gives "none". This affects 40 % of starts on a 10 ms grid at 60 fps. The `words` movement would show no letters.
- *Fix:* "Limit the time since the start to at least 0, for words and movements." Add a case, such as a start at 1340 ms, whose first frame is at 1333.3 ms.

**7. `split_text` and `join_texts` have gaps (§4.5).**
- Texts can have keyframes counted from their start (`document.hpp`, `Keyframe`). Neither operation says what happens to them.
- If the word nearest to `at_ms` is the first, the first half is empty.
- Joining texts 1 and 3 leaves text 2 underneath.
- *Fix:* the second half's keyframes shift by the split time, with the value at the cut kept. A join keeps the first text's. Choose only among words after the first. Reject a join if another text of the track starts in between.

**8. The timeline doesn't work as described (§4.7).**
- `ItemRow` is a C++ row struct. `TimelinePanel.qml` has two `Repeater`s that create a `ClipBlock` and a transition rectangle for *every* item, and hide those out of view. "Must only make those in view" is a redesign without a plan.
- *Fix:* either set a measured limit for 2000 items and keep the `Repeater`s, or specify a model filtered to the visible range.

**9. The measurement can't be run as written (§4.8).**
- `scripts/measure_playback.sh` calls `editor --measure <video>`, which plays files, not projects. `--measure-cuts` builds its own project.
- *Fix:* add an option `--captions` to `--measure-cuts` (`main.cpp`, `measure_project`) and name it in a step.

## Findings: minor

**10. Image cache (§4.2).** `same_style` in `frame_drawer.mm` lists four fields by hand, so a new font wouldn't repaint. Say: "It compares all style fields except rotation, `enter` and `leave`." The cache also compares the *zoom* that follows from the scale. `pop` passes through zooms 0.5, 1, 2 and 1, so each caption is painted several times. Say whether that is accepted.

**11. "Looks exactly as before" conflicts with the block's `middle` (§4.2).** Without a box, today's middle is that of the *ink*. A block middle would shift old texts with an animated scale. Keep today's value, taken before outline and shadow are added.

**12. Shader (§4.2).** `place` in `image.vert` is a fraction of the canvas, so rotating about a point in pixels also needs the canvas size. `more` has three free values for it.

**13. `letters` (§4.3).** It counts code points of the stored text, but uppercase can change the count (ß to SS) and `break_lines` replaces spaces. Say which text is counted. Also give the unit of `rise`: the test expects pixels, but `text_motion` doesn't get the canvas.

**14. Step order (§4).** The `words` movement (step 2) reads `TextItem.words`, which step 3 adds. Move the field to step 2, or that case to step 3. Also say whether `highlight_box_color` alone sets `TextLayer.word`.

**15. Existing tests and texts (§4.8).** `ToolSchemas.AreExactlyTheWebApps` compares the schemas of `add_text` and `update_text` with `tools.json` and counts the operations. Name the fixture change, to be made by hand. Also name `describe.cpp`: without entries, history shows "add captions" and errors show their raw text.

**16. "Remove the captions" (§4.5).** The agent may delete only empty tracks (`tracks.cpp`), and `delete_text` takes one id. Allow it to delete the caption track, or tell it to hide the track.

**17. Grouping (§4.6).** "Joined with the next" has no answer for the last caption, where `too_short` would reject the whole group. It can also exceed `max_words`. Suggest: join with the previous one if there is no next, and allow the extra word. Chinese, Japanese and Thai words come without spaces (`transcript.cpp`, `is_spaced`), so single spaces would be wrong there. Exclude these languages or give a rule.

**18. Tool answer (§4.6).** Say that `cut_silences` keeps its `cut: {ranges, removed_ms}` answer (`agent_test.cpp:923`), and name the key for captions.

## Test values recalculated

- **Checked:** `break_lines` (both), alignment 810/910/1010, 162 px, word at 420 and 450, both fades, `rise` 13.5 px, `pop` at `T`, `type` 5 letters, the whole grouping table with its `words`, and the three `fit_words` examples.
- **Wrong:** none.

**Claims that hold:** `app` may include `agent`; `plan_captions` fits the folder rules; the ripple moves whole texts; an edit with several requests is one undo step; `TextImage` has `middle`. In three stored transcripts under `data/eval` (10,546 words in all) no word was empty, overlapping or made of several words.

## Not checked

- No build, tests or app run. Performance and the look of the styles are not judged.
- Fonts: I saw files for all 11 families on this Mac, but didn't check how Qt resolves the names, or macOS 13.
- `QTextLayout` with right-to-left text, and the token cost of the larger schemas.
- Plan 22's `split_at_shots`, plan 26, and earlier critiques.
