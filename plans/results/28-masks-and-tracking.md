# Results: masks, moving effects and green screen (plan 28)

[Plan](../28-masks-and-tracking.md). Part 4 (faces) isn't built yet.

## Part 1: masks (2027-01-02)

Decision: D-P28-1.

### Tests

All 261 tests pass with the preset `app`. New: every row of the plan's table, drawn by the GPU; 62 cases for `set_mask` and for what other operations do with masks (`tests/cases/operations/masks.json`); effects of several passes inside and outside a mask; export against preview; dragging a mask in the window.

### Evaluation

`gemma4-12b` on NRP, only the affected cases, no full run.

| Case | Result |
|---|---|
| 26 "Show the second clip in a circle" (new) | 4/5. In the failed run the ellipse had equal percentages for width and height, so it was 1.78 times as wide as high |
| 15 blur at the end, 16 blur a face (still not supported) | 2/2 each |

### Where the code differs from the plan

- `mask_now` is in a file of its own, `src/playback/mask_place.*`. `LayerEffect` holds the row of the effect's table and its values instead of the document's `Effect`.
- An ellipse never stores `corner_percent`: `set_mask` drops it.
- The model already doesn't get `searched`, and a call with it is refused. The plan has this in part 4.

### Decided while building, not confirmed by the user

- A new mask in the window covers 60 % of the width and height, in the middle.
- "Square" is a rectangle whose sides are equal in the file's pixels. Its width and height change together.
- While a mask is changed on several clips, the values of the clip selected last go to all. If only the soft edge or "Everything but this area" changes, and all have a mask, their places stay.
- A mask of several areas can't be dragged, as one that moves.
- With one clip, the edge of its crop is always shown on the preview while it is paused.

### Not done

- The row "Blurred faces" for several clips, whose x calls `blur_faces`: that tool comes with part 4.
- Trying masks by hand in the real window.
