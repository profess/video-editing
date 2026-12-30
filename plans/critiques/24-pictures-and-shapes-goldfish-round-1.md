# Goldfish review of plan 24, round 1

**Reviewed:** working-tree file `plans/24-pictures-and-shapes.md`, git blob `b961094276f0e93fc86824ed18a880a911fc5300`, on commit `e497c9c`, 2026-12-30, by a fresh agent that got only the path of the plan and the review rules.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish review: plan 24, Pictures and shapes

## Verdict: changes needed

| Step | Verdict | Why |
|---|---|---|
| 1 Stills: media, drawing, export | changes needed | Four places in the code break what the spec promises (findings 1 to 4) |
| 2 Stills in the window and for the agent | ready after small fixes | Findings 9, 13 |
| 3 Shapes: document, operations, drawing | changes needed | Number types, clearing the gradient, keyframe rules, deleting tracks (findings 5 to 8) |
| 4 Shapes in the window and for the agent | changes needed | Depends on step 3, plus finding 12 |

The two main ideas (stills as media, shapes as a second list) fit the code.

## Phase 1: documents only

### Comprehension

- **Goal:** pictures and five shapes, editable in the window and by the agent, and identical in the export.
- **Stills:**
  - ImageIO reads them. They are assets with `is_still` and a length of one hour.
  - `new_clip` moves the range to the middle of the hour. The default length is 5 s and the most is 30 min per clip.
  - They have no speed. Everything else works as for clips.
- **Shapes:**
  - `OverlayTrack.shapes`, optional, drawn below that track's texts.
  - `add_shape`, `update_shape` and `delete_shape` follow the text operations; `new_track_below` is for backgrounds.
  - Keyframes for opacity, scale, x and y. `reveal` makes progress bars.
- **Drawing:** a BGRA texture with its own shader for stills, and a distance formula in one shader for shapes. Preview and export share both.
- **Order:** still engine, still UI and agent, shape engine, shape UI and agent.
- **Left out:** transparent video, SVG, Lottie, stickers, drawing by hand and more.

### Questions I would have to ask

- **Step 1:** none from the documents alone.
- **Step 2:** none.
- **Step 3:**
  - Are the style numbers whole numbers or decimals?
  - How is `second_color` removed again?
  - What happens to `x_percent` when x is animated? What are the keyframe limits for x and y, and what is `scale_percent` a percentage of?
  - When a shape starts later than a text on the same track, which is on top?
- **Step 4:**
  - How long is a "Background" in an empty project?

## Findings

Findings 5 to 8, 10 and 12 were visible in the documents, or partly so; the code confirmed them. The rest come from phase 2.

### Blocking

**1. §4.1 Indexing: `is_still` never reaches `analyze`.**
- `indexer.cpp:65-68` builds `MediaFacts` from `AssetInfo` with only length, sound and video. The spec names only `analyze.cpp`.
- In the app, a still would therefore go through FFmpeg's shot and motion detection.
- *Fix:* "`facts_of` in `src/app/background/indexer.cpp` passes `is_still` on. `motion` and `beats` are `skipped`."

**2. §4.3: upcoming stills go to the video decoder and are not read ahead.**
- `Preview::prepare_upcoming` (`preview.cpp:110-134`) calls `pool_.get` for every clip that starts within 1.5 s. The spec changes only `current`.
- Each still would then be opened with FFmpeg. Its ImageIO read would start only at the cut, with `complete = false`, so the old frame stays on screen. That endangers the 1 % target for the slideshow.
- *Fix:* "`prepare_upcoming` asks `StillStore` for stills. The store also keeps those. A changed path is read again."

**3. §4.2 "transitions need nothing" is wrong for transparent stills.**
- `scene.cpp:156` fades the outgoing clip only if the incoming place doesn't cover the canvas.
- With a canvas-filling transparent PNG, the old clip stays fully visible behind it and vanishes on the last frame.
- *Fix:* "In `add_transition`, a transparent incoming layer counts as not covering." Add a playback case.

**4. §4.3 Export: "reads a still once per asset" keeps every picture until the end.**
- 4096 × 3072 × 4 bytes is 50 MB per picture: 1 GB for the twenty-photo test, 5 GB for a hundred.
- *Fix:* "`keep_only` also drops stills that the current frame doesn't use."

**5. §4.5: the number type of `ShapeStyle` is missing, and the examples contradict the convention.**
- All percent fields in `document.hpp` are `IntBetween`. The spec needs `height_percent` 1.5 (progress bar), an outline of 12.5 (test) and bars of 12.81.
- *Fix:* State the type of each field. Simplest is decimals for size, place and outline. Otherwise change the examples and the test.

**6. §4.5 and §4.6: a gradient can't be removed.**
- `second_color` is usually absent, and an omitted patch field means "keep" (`TextStylePatch`).
- *Fix:* Accept `"none"` in the patch, as `set_transition` does, and say that it clears the field.

**7. §4.5 and §4.6: the keyframe rules for shapes are missing.**
- `can_animate` takes a track, not an item, and allows only opacity and scale on overlay tracks. Letting x and y through there would allow them for texts too.
- `limits_of` gives -100..100 for x and y, but the shape's field allows -200..200.
- Clips clear the constant when an animation comes, and the other way round (D-033). Texts have no constants.
- *Fix:* "As for clips: a keyframe clears the constant in `style`, a constant ends the animation. x and y keyframes go from -200 to 200 on shapes. Scale multiplies width and height about the middle. `can_animate` and `limits_of` get the kind of item; texts stay as they are."

**8. §4.6 "`delete_track` … need nothing" is wrong.**
- `tracks.cpp:87` counts only `items_of(track)->size()`. A track with only shapes counts as empty, so even the agent could delete it with its shapes.
- §4.5 does list `tracks.cpp`, so the spec contradicts itself.
- *Fix:* "`delete_track` counts shapes too", with a rejection case.

### Minor

**9. §4.4: dropping a still snaps as if it were an hour long.** `media_drop` (`drag.cpp:177`) passes `asset->duration_ms` to `snap_block`. *Fix:* use 5000 ms for stills.

**10. §4.5 against §4.8: drawing order.** "Shapes lie below the texts" contradicts "the later start is drawn on top". *Fix:* in §4.8, "among shapes, the later start is on top; texts are always above".

**11. §4.7: `fwidth(d)` leaves a line inside flat ellipses.**
- When the middle lies on a pixel centre, `d` jumps between two rows. I calculated a cover of 0.74 for half sizes 200 × 40, and 0.51 for 960 × 8.
- *Fix:* divide by the canvas pixels per drawn pixel, passed in the block. Make the quad's margin 2 **drawn** pixels: in a small preview of a 4K project, 2 canvas pixels are less than half a drawn one.

**12. §4.8: ready-made shapes at the limits.**
- "Background, whole project" has length 0 in an empty project and is rejected as `too_short`. *Fix:* use 5 s there.
- At 2560 × 1080 the bars are 0.41 % high, below the minimum of 1. *Fix:* lower the minimum or say that no bars are added.
- The progress bar at y 49 ends at 49.75 %, about 3 pixels above the bottom edge at 1080p. *Fix:* use 49.25.

**13. Existing tests that compare exactly.**
- `OffersTheWebAppsTools` compares the description of `add_clip` with `agent_tools.json` and counts `+ 11` tools.
- `analysis_test.cpp:80` compares all fields of `MediaFacts` with `expected.json`.
- `ReadTools` compares `get_project`, so an always-present `shapes` list would fail.
- *Fix:* name these as changes to make by hand, and let `get_project` show `shapes` (`shape_id`) only if there are any.

**14. §4.5: `describe.cpp` is missing from the list, and the final grep won't find it.** It holds the history texts, the message for `shape_not_found`, and "clip or text" wording.

**15. §4.3: large logos may flicker or look jagged.** `stored()` takes at most 4 × 4 samples. A 4096-pixel logo at 12 % of 1920 is reduced 17.8 times. *Fix:* mipmaps, or read the still at about its drawn size.

**16. §4.2: name the rule and field for the 30-minute limit.** Presumably `source_range_invalid`. The window's message for that rule is "The file has nothing there", so the spec's text would reach only the agent.

**17. §4.9: small gaps in the tests.**
- The outline row has no shape size. With the usual 30 × 30, pixel (4, 32) is black; it needs 100 × 100.
- "(128, 0, 0, 128) in memory" is RGBA order. In 32BGRA the bytes are 0, 0, 128, 128.

## Test values recalculated

| Checked | Result |
|---|---|
| Red rectangle 16 to 47, and 32 to 63 at x 25 | correct |
| Gradient 2, 126, 253 | correct (1.99, 125.5, 253.0) |
| Reveal half way, 31 white and 32 black | correct |
| Triangle and arrow points, including the arrow tip (62, 32) | correct |
| Outline 12.5 % = 8 pixels | correct, only for a 100 × 100 shape |
| Bars formula | 12.81 % each at 16:9; at the sides from 2.39:1 on |
| Range 1 800 000 to 1 803 000, 30 min limit | correct |
| `frame_count` 1 | today's formula gives 3600, so `facts_of` needs the special case the spec asks for |

Other claims that hold:
- 27 files use `items_of` or `TextItem`.
- The project file is at format 2, and `put_media` inserts by position.
- `analysis_test.cpp` already tests `probe`.
- `qsb` accepts the `#include`.
- ImageIO returned 20 × 40 for a 40 × 20 JPEG with orientation 6 and didn't enlarge it. It gives no type for a text file named `.png`.

## Not checked

- Nothing was built and no test was run.
- Whether changing `look.glsl` rebuilds both shaders.
- Speed and memory with real HEIC files, and the playback target.
- What `probe` says today for each picture type and for GIFs.
- `layout.cpp`, most QML files and the Python evaluations in detail.
- Whether the prompt texts work with a real model.
