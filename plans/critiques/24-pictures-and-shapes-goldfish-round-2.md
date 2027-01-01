# Goldfish review of plan 24, round 2

**Reviewed:** working-tree file `plans/24-pictures-and-shapes.md`, git blob `16a145f7822d145edc1231809538310d0f38b6a5`, on commit `c65b96d` with the uncommitted changes of plan 23, 2027-01-01, in a fresh session that read round 1 only after its own findings.
**Scope:** the whole plan. The app was not built and no test was run.

**Status of the findings:** all are worked into the plan. [Round 3](24-pictures-and-shapes-goldfish-round-3.md) found them resolved.

## Verdict: changes needed

| Step | Ready? | Findings |
|---|---|---|
| 1 Stills: media, project file, drawing, export | no | 1, 4 |
| 2 Stills in the window and for the agent | no | 2, 3, 5, 7 |
| 3 Shapes: document, operations, drawing | no | 6, 8 |
| 4 Shapes in the window and for the agent | no | 5, 6, 9 |

The design holds, and the fixes of round 1 are in the plan. What is missing comes mostly from plans 21 to 23, which were built around or after the time this plan was written. The proposals in §6 also still wait for the user.

## 1. Comprehension

- A picture is an asset read with ImageIO, with `is_still` and a pretended hour of length. Its clips are ordinary clips whose range starts at 1 800 000 ms, so they can grow both ways. 5 s without a length, at most 30 minutes, no speed.
- A shape is a new item in a second list, `OverlayTrack.shapes`, below the texts of its track. Three operations follow the text ones. `new_track_below` is for backgrounds; `reveal` makes a progress bar.
- Stills get a texture with mipmaps and a shader of their own; shapes one shader with a distance formula. Preview and export share both.
- Left out: transparent video, SVG, Lottie, stickers, drawing by hand.

What was agreed is only known from the plan, so this can't say whether the plan matches the discussion.

## 2. Findings that block

**1. An alpha channel doesn't mean transparent (§4.1, §4.2). Tested.**
- `has_alpha` comes from the head of the file. A screenshot made with `screencapture` reports `HasAlpha` 1, and none of its 240,000 pixels is transparent.
- Each such picture would count as not covering. In a dissolve the old clip then fades out while the new one fades in: half way, a quarter of the light is missing, so a slideshow of screenshots dips to black at every cut. `Preview::current` would also draw everything below.
- *Fix:* `has_alpha` means that a pixel is not opaque. If the header names an alpha channel, `probe` reads the picture once (on the importer's thread) and looks; otherwise the head is enough. Test: an opaque PNG with an alpha channel gives `false`.
- To decide: window screenshots have transparent corners (810 to 1014 pixels in those of `docs/images/`), so they would still dip. Accept it, or ignore a small share such as 1 %.

**2. `replace_clip` doesn't know stills (§4.2). Read in the code.**
- It doesn't use `new_clip`. A still put in place of a video starts at `source_in_ms` 0, so it can't be made longer on the left, and asking for more than 0 means nothing to the user.
- A clip with a speed keeps its `retime`, so a still gets the speed that `set_clip_properties` refuses.
- *Fix:* for a still, `source_in_ms` is ignored and the range starts at 1 800 000; the clip keeps its length on the timeline and loses its speed. `source_range_invalid` above 30 minutes. Say what happens from still to video (starts at `source_in_ms`, as today). Two cases.

**3. The agent's search tools hand out ranges that `add_clip` refuses (§4.4). Read in the code.**
- A still has one shot of an hour, so `search_footage` gives `source_in_ms` 0 and `source_out_ms` 3 600 000, and `get_asset_footage` logs the same. The prompt (`system_v4.md`, line 6) says these times "need no conversion for add_clip".
- The line of the library summary says "1 shot" and not that the file is a picture.
- *Fix:* both tools and `library_summary` say "picture" and give no source times for stills. Name `src/footage/search.cpp`, `library_tools.cpp` and `library_summary.cpp`.

**4. A still with effects reads its texture too early (§4.3). Read in the code.**
- "Drawn into the work picture in the same way as a video" isn't enough. A video needs no upload. A still's upload and mipmaps would go into `updates`, which runs with the main pass, but `with_effects` draws before that with a batch of its own. The first frame would sample an empty texture, and in an export that is a wrong frame.
- `with_effects` also takes a `VideoPart` and a `VideoBlock`, and keeps one `work_pipeline` made for the video shader.
- *Fix:* the upload goes into the batch of the first pass that reads the texture; a second work pipeline for stills. Test: a still with `blur`, in the very first frame drawn. Delete "if built": plan 21 is built.

**5. The check for likely mistakes misjudges stills and shapes (§4.5). Read in the code.**
- `find_issues` counts every clip on a visible video track as a picture. A logo for the whole video therefore hides every real gap under it.
- The other way round, a background shape doesn't count, so a title card on a background is reported as "There is no picture" and the review round asks the agent to repair it.
- *Fix:* a clip of a still counts only if it has no transparency and its place covers the canvas, or if it is on the main track; a filled rectangle that covers the canvas counts as a picture. Two cases in `footage_test.cpp`.

**6. Plan 22 and 23's commands have no rule for shapes (§4.5, §4.8). Read in the code.**
- The grep finds `copy_items.cpp` and `quick_edits.*`, but the plan doesn't say what they should do, and `PlacedItem` has only `clip` and `text`: with a shape selected, `id()`, `start()` and `delete_items` would read a null text.
- `S` with a shape selected would split the topmost clip under the playhead.
- *Fix:* a table in §4.8. Proposal:

| Command | On a shape |
|---|---|
| Delete, also several | `delete_shape` |
| Copy, paste, duplicate | `copy_items`, with its description and error text |
| Split, join | nothing happens; `S` must not split a clip below |
| Paste properties | style from shape to shapes |
| Change with several selected | style to all selected shapes, as for texts; needs one `update_shape` each in one step |

## 3. Smaller findings

**7. §4.9: the playback check can't be run as written.** `measure_playback.sh` measures single files named `*.mp4`. Projects are measured with `editor --measure-cuts`, which takes one video. *Fix:* an option such as `--stills <folder>` in `measure_project`, named in §4.9.

**8. §4.5: `limit()` in `params.cpp` also needs decimals.** It reads `minimum` with `to_integer`, which gives nothing for 0.1, so a width of 0 would pass and could end the run as an `InvariantViolation`. *Fix:* name it, and test that `width_percent` 0 is `params_invalid`.

**9. §4.8: what the buttons make.** Start and length are given only for "Background". *Fix:* the five shapes start at the playhead and last as long as a new text; the cinema bars last as the background does. At exactly 2.39:1 the height is 0 and would be refused: no bars then.

**10. §4.7: axes of `reveal` and `gradient_degrees`.** Both are calculated from `p`, so they turn with the shape. Say so in the table of §4.5.

**11. §4.8: `evals/support/notation.py` repeats the C++ notation** and needs shapes too, like `document.py`.

**12. §4.2: a logo "as long as the project" fails in a project of more than 30 minutes** (plan 15 is about such projects). *Fix:* the prompt says to use several clips there, or a longer pretended length than an hour.

**13. Stale words.** "27 files" in §3 is the count before plan 23. §4.9's tool count has to be taken from the test at the time (`+ 26` now).

## 4. Checked and right

- Recalculated: all drawing rows of §4.9, the bars (12.8 % at 16:9), the progress bar at 49.25 and the reading of a half transparent red pixel.
- Read in the code: the project file is at format 2 and `put_media` inserts by position; `prepare_upcoming`, `facts_of` in `indexer.cpp`, `delete_track` and `media_drop` need what the plan says; `editor-cli` reads assets with defaults, so new fields of `AssetInfo` don't break its requests; `add_text` already keeps off the caption track, so shapes that follow it do too.

## 5. Not checked

Speed and memory with real pictures, whether changing `look.glsl` rebuilds both shaders, the prompt with a real model, and most QML files.
