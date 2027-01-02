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

## Part 4: faces (2027-01-02)

Built: the layer `faces` of the footage index (Apple's Vision, 5 pictures per second, on this Mac), the tools `list_faces`, `blur_faces` and `follow_face`, "Blur Faces" and "Follow the Face" in the menu Clip, the row "Blurred faces" for several clips, "Blur faces again" on a clip that shows more than was searched, the switch in the settings, and the rule `faces_not_searched` for the agent. Decisions: D-P28-2 to D-P28-4.

### Tests

`face_tests`: 43 cases, among them every project frame around a cut with one and with five faces on each side, clips that begin at 0, 7 and 16 ms and speeds of 50, 100, 130 and 230 % (R4-1). Vision runs for real on `tests/fixtures/media/face.mp4`. The whole suite of the preset `app` ran once: 357 of 359 passed, `Window.DrawsNewPicturesWhilePlaying` was skipped (it needs a display), and one test of `analyze` didn't know the new layer; it was corrected and passes.

### Measured

Debug build, MacBook with other work running at the same time (load about 20), one run each. `FACE_VIDEO=<file> face_tests --gtest_filter='*MeasuresAVideo'` repeats it.

| File | `motion` | cuts | `faces` |
|---|---|---|---|
| 1670 × 1080, 60 fps, 30 s | 5.7 s | 13.0 s | 11.4 s |
| 3456 × 2234, 120 fps, 122 s | 79.7 s | 14.6 s | 64.9 s |

- This is over half the time of `motion`, where the plan says 3 pictures per second instead of 5. But Vision takes only 12.5 ms per picture (measured alone), about 2 s of the 11.4; the rest is reading and decoding every picture. 3 per second would save under a tenth, so it stays at 5.
- Both files are screen recordings without people. No face was found in them, which is right.
- **Size:** an interview of 30 minutes, a face that always moves, cut into 100 clips: blurring all adds 0.5 MB to the document. Every later edit stores the document again, so the 20 MB of the plan are reached after about 40 edits. 2.1 s in the debug build.

### A face that fills the picture

The plan asked whether it can be recognised at amount 60. **Yes, it can** with `blur` (looked at with a face that takes over half of the picture's height), and at 90 it is hard to tell. `pixelate` hides more at the same amount. So the usual amount now grows with the face, up to 100, and for a face over half of the height the answer says that it may still be recognised.

### Evaluation

`gemma4-12b` on NRP, only the affected cases, before the amount for large faces was added. No full run.

| Case | Result |
|---|---|
| 16 "Blur the face of the person" (now it must be blurred) | 2/2 |
| 36 "Make this vertical, and keep the speaker in the picture" (new) | 2/2 |
| 26 "Make this a vertical video for TikTok" | 2/2 |
| 31 "The first clip is shaky, fix that" | 2/2 |

### Not done

- **No real footage of people was tried:** there is none in `data/`. An interview, two people walking past each other, and a crowd are still to be looked at by hand. How many faces Vision misses there is not known.
- Trying it by hand in the real window.
- **Stabilising (plan 29 §4.8a):** `blur_faces` leaves stabilised clips out and names them; `follow_face` works on them and adds a note.

### With plan 27 (clips whose time runs otherwise)

After merging plan 27, masks and faces work on clips that run backwards, change their speed, freeze or repeat:

- **Blurring** works on all of them. Checked at every frame around a cut, with five faces on each side: backwards at 10, 50, 100 and 230 %, a ramp, there and back, and freezes at and before the cut. Also in both pictures of a push.
- **Following** works forwards and backwards, also with a ramp. A clip that freezes, turns around or repeats can't have keyframes (plan 27), so `follow_face` changes nothing there and says why.
- Backwards there is no `hold`, so at a change of the shot the clip gets two keyframes between the same two frames. At very low speeds these can lie a few frames apart, because the file's times are whole milliseconds.
- Which picture of the file is shown is now worked out in one place, `src/document/shown_picture.*`, for playback and for faces.

Evaluation after the merge, with the prompts of both plans and the stronger blur for large faces (`gemma4-12b`): 16 "Blur the face of the person" 2/2, 37 "Play the second clip backwards" 2/2, 39 "Make this vertical, and keep the speaker in the picture" (36 before the merge) 2/2.

Tests after the merge: the whole suite ran once, 392 of 397 passed and one was skipped (no display). Four tests that wait for the indexer ran into their limit of 10 s, because it runs at a low priority and now looks for faces too. The limit is 30 s now, and all tests of the app and the window pass, run at the same time as before.
