# Results: pictures and shapes (plan 24)

2027-01-01. [Plan](../completed/24-pictures-and-shapes.md). All four steps are built. Decisions: D-053 (pictures), D-054 (shapes).

## Tests

255 tests pass with the preset `app`; `Window.DrawsNewPicturesWhilePlaying` was skipped, because it needs a display. New: case tables for stills and shapes, drawing of both at known points, placing, snapping and drags of shapes, the window's Shape menu and inspector, an export with a shape.

## Measurements

Release build, on battery with Low Power Mode, 1080p at 30 fps. `editor --measure-stills <folder>`, with 20 **generated** photos of 12 MP (HEIC and JPEG), 3 s each, a dissolve at every cut:

| | Result | Limit |
|---|---|---|
| Pictures dropped while playing | 11 of 1,786 (0.62 %) | 1 % |
| Pictures late after a cut | 0 | |
| Opening the project | 0.15 s | |
| Scrolling the timeline, median / worst | 14.6 / 47 ms | |
| Dragging, median / worst | 14.0 / 50 ms | |
| Export of the 60 s | 11.1 s | |

A 48 MP HEIC: 4 ms to probe, 336 ms to read.

Looked at: an exported frame with a soft-edged PNG logo and every shape, and screenshots of the Shape menu and the inspector. All looked right; the inner corners of outlines are slightly round.

## Evaluation

`gemma4-12b` on NRP, only the affected cases, no full run.

| Case | Result |
|---|---|
| 23 logo | 2/2, but wrongly (below); 0/2 out of time; 2/2 twice with the corrected check |
| 25 slideshow | 2/2; 0/2 out of time; 0/2 on a track of its own; 2/2 with the final prompt |
| 24 progress bar | 2/2, then 3/5, and 4/5 with the final prompt |
| 5 title, 13 background, 14 vignette | 2/2 each, before the last two changes about pictures in the prompt |
| 9 "Part 1", "Part 2" | 0/2 (out of time at 180 s), then 2/2 in 129 and 151 s. It was 2/5 before this plan |
| 22 yellow title with a black outline | 1/5, then 2/2 twice |

- **Case 22 got worse through this plan.** With the shape tools in the request the model left out `outline_color` and still said that it made an outline. Three changes were made together, so it isn't known which helped: the looks of shapes are described once (`update_shape` points to `add_shape`, as in D-052), the rule about boxes no longer names the outline fields, and the rule about `set_text_style` says what a black outline is.
- **The first passes of case 23 were wrong.** The model had put the logo at `x_percent` 88, outside the picture, and the check only asked for more than 20. Now the check wants it inside, and the prompt gives the numbers of two corners and says that 50 is the edge.
- **Case 25:** the model once made a new track above the empty main one. It looked right, but the prompt now says to use the main track.
- The runs out of time had stalled in their first answer, before any edit; the server was slow.
- **Case 24 is not reliable.** In the failed runs the model draws the bar but leaves out `reveal`, so the bar doesn't grow.

## Where the code differs from the plan

- `still_size` is an extra function in `src/media/still.*`.
- The functions that the shaders share (`look.glsl`) take parameters.
- `speed_percent: 100` on a picture is accepted, because it changes nothing.
- `CaptionOptions` of `src/analysis` is now `ShotCaptionOptions`; the name was taken twice.
- `filled: false` or an `outline_color` alone gives an outline of 1 percent. Otherwise nothing would be seen of it.
- The three shape operations are in one file, `operations/edits/shapes.cpp`.
- `shape_corners` is in `src/playback`.
- `ColorRow.qml` was taken out of `TextProperties.qml`, for both inspectors.
- Repeated clicks reach the item below only on overlay tracks.
- `--measure-stills` always uses dissolves.
- Pasting the look of a shape leaves out what is animated in either one.
- `get_clips` and the project view list `shapes` only if there are any.

## Not done

- Real phone photos: the measured ones are generated.
- Watching the playback in the real window, and trying the app by hand with a mouse.
- A full evaluation, and anything with Claude.
