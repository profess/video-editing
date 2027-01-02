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

## Part 2: effects and looks that change (2027-01-02)

### Tests

All 262 tests pass with the preset `app`. New: 42 cases (`tests/cases/operations/changing_effects.json`) for keyframes of amounts, rotation and look, and for what split, slip, `replace_clip` and `copy_properties` do with them; the values of `overshoot` and `bounce` from the plan; the strength of an effect animated in the window.

### Evaluation

`gemma4-12b` on NRP, only the affected cases, no full run.

| Case | Result |
|---|---|
| 27 "Blur the picture only from second 10 to 12" (new), first wording | 0/2: linear keyframes, so the blur grew over the whole clip |
| the same, rule with a description of `hold` | 2/5: one more linear, two stopped after 180 s |
| the same, rule with the keyframes written out (committed) | 2/2, in 111 and 126 s |
| 15 blur at the end, 7 | 2/2 each, before the last wording |

The wording was changed twice after looking at failures of this same case, and the last one has only two runs. So 2/2 doesn't say how reliable it is.

### Where the code differs from the plan

- The table of animated properties covers clips. Texts and shapes have few properties and no constant fields to clear.
- Case 27 also accepts a split.

### Decided while building, not confirmed by the user

- With several clips selected, the strength of an effect that has keyframes can't be changed in the window.
- "Only on a part" now also works with one clip that has the same effect twice.

### Not done

- Trying it by hand in the real window.

## Part 3: green screen (2027-01-02)

### Tests

All 263 tests pass with the preset `app` (78 + 185, in two halves). New: every row of the plan's table, drawn by the GPU over black and over white, which gives both the colour and the opacity; the old clip of a dissolve fades out under a clip with such an effect.

### Evaluation

`gemma4-12b` on NRP, only the affected cases, no full run.

| Case | Result |
|---|---|
| 28 "The second clip was filmed in front of a green screen. Put a plain white background behind it" (new), first wording | 0/2: `chroma_key` was right, but the white rectangle kept its usual size of 30 % |
| the same, with the size of the rectangle in the rule (committed) | 2/2 |
| 13 "Remove the background" (still not supported) | 2/2, before the last wording |

The wording was changed after looking at the failures of this same case, and the last one has only two runs.

### Trial

**There is no real green-screen recording in `data/`, so the trial the plan asks for hasn't been made.** Instead a drawn head with thin strands of hair was put before an unevenly lit green with noise and compressed as H.264 (4:2:0, crf 23), and drawn with the usual settings over black:

- the green is gone everywhere, also in the dark corner;
- no green fringe is left at the edges;
- strands about 2 pixels wide in 1080p break up into short pieces. A lower amount should keep more of them; this wasn't tried.

### Decided while building, not confirmed by the user

- The constants of the formula stay as in the plan.
- An effect that is switched off, or whose amount is 0 now, doesn't make the clip transparent. One that works only inside a mask does.

### Not done

- A real recording with hair over a photo, and tuning the constants with it.
- Trying it by hand in the real window.
