# Goldfish review of plan 26, round 1

**Reviewed:** working-tree file `plans/26-export-options.md`, git blob `a78ac09631790b1ebbd43083a5b131547375feae`, on commit `e497c9c`, 2026-12-30, by a fresh agent that got only the path of the plan and the review rules.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish review of plans/26-export-options.md

## Verdict: changes needed

| Step | Verdict |
|---|---|
| 1 Options, sizes, range, formats | ready (minor text fixes) |
| 2 Sound, picture, GIF, caption files, dialog | changes needed (5) |
| 3 `resize_project`, vertical copy | changes needed (1 to 4) |
| 4 Reading caption files | changes needed (6), and waits for plan 23 |
| 5 Documents | ready |

## Phase 1: comprehension

- **Goal:** more kinds of export, caption files in and out, and a project size that can change later.
- **In the document:** only the new size, clip scales and font sizes. Export options stay in the app's settings, without the range.
- **Export:** one loop draws frames `first..end` with the same drawer and mixer, into a target of another size. Writers are exchangeable: movie (H.264, HEVC, ProRes), sound, GIF. A picture is one PNG.
- **Captions:** pure functions turn an overlay track into SRT, VTT or a `mov_text` track.
- **`resize_project`:** `fill` scales unscaled "contain" clips on the main track until they cover. `keep` leaves bars. Fonts follow the shorter side, and times don't change.
- **Agent and window:** the agent gets `resize_project` but can't export. The window gets the dialog, "Save picture…", a size button and "Make a vertical copy…".
- **Left out:** frame rate changes, MP3, AV1, transparency, a queue, and more.

**Questions I would have to ask**

- **Step 1:** none.
- **Step 2:**
  - Where does the user choose M4A or WAV?
  - How does a GIF get the project's own size?
- **Step 3:**
  - What happens with locked tracks?
  - What happens on a second resize?
  - Which rule code covers odd or too heavy sizes?
- **Step 4:**
  - Does the file replace the present captions?
  - What about cues that overlap or are too short?

## Blocking findings

**1. §4.6: `resize_project` can save a project that no longer opens** (phase 2)
- The spec names only the ranges. Even sides and `width · height · fps ≤ 1920 · 1080 · 240` are checked only in `parse_document` (`src/document/document_json.cpp:9-20`).
- `validate_document`, which runs after each operation, doesn't check them (`src/document/invariants.cpp`).
- Loading and undo parse the stored JSON, and a failure gives "The project file is damaged." (`src/project/project_file.cpp:128-129`).
- The free size fields or the agent could enter 1081, or 4K at 120 fps.
- **Fix:** "Both sides even, otherwise `size_not_even`. At most `kMaxPixelRate`, otherwise `size_too_heavy`. Both have a field, a plain message and a reject case. `validate_document` checks both too." Also say how the list rounds, for example 562 at 16:9.

**2. §4.6: an agent's proposal would appear distorted** (phase 2)
- `canvas_width()` and `canvas_height()` read `project_.document()`, not the proposal (`src/app/editor/editor_session.cpp:153-158`).
- The preview gets the proposal (`:170`), and `PreviewPanel.qml:17` takes its shape from `canvasWidth`. A 9:16 proposal would be stretched to 16:9. `NOTIFY` alone doesn't help.
- **Fix:** "They read `document()`, so a proposal shows in its own shape. The export dialog uses the saved project's size." Add a window test with a proposal.

**3. §4.6: `fill` works only once** (phase 1, confirmed by calculation)
- After the first resize, every clip has "a scale of its own", so a second one skips it.
- 16:9 → 1:1 gives 178. Then 9:16 leaves the picture 1082 of 1920 pixels high, with bars.
- 16:9 → 9:16 → 16:9 leaves clips at 316 %. "Make a wide copy" of a vertical copy does the same. Trying sizes from the list is normal use.
- **Fix:** "A scale equal to what `fill` gives on the old canvas counts as none. If the new value is 100, the field is removed." Add both sequences as cases.

**4. §4.6: nothing about locked tracks** (phase 1)
- The document says "No operation may change this track's items", but this operation changes the main track's clips and all fonts. `check_unlocked` exists for this (`src/operations/support/common.cpp:100`).
- **Fix:** choose one: refuse with `track_locked`, or allow it as a recorded exception. I suggest refusing if a locked track would change.

**5. §4.4: `mov_text` without its sample description** (phase 2)
- The spec describes only packets. FFmpeg's MP4 muxer writes the subtitle description from the stream's extradata (`libavformat/movenc.c:2372`). Without it, the required style, box and font table are missing.
- FFmpeg would probably still read the file, so the planned test wouldn't notice. QuickTime may not show it (I didn't try).
- **Fix:** "Set `codecpar->extradata` to the default sample description listed in `movtextenc.c`, `encode_sample_description`." The test should check that extradata is there.
- The muxer already adds empty samples for gaps (`movenc.c:7825-7855`), so the rule about empty packets can go.

**6. §4.7: the call to `add_captions` doesn't fit plan 23** (phase 1)
- There, `add_captions` takes a `style` patch, at most 500 captions, and a `mode` whose default replaces the caption track. `look` belongs to `make_captions`.
- **Fix:** state these:
  - The style comes from plan 23's function for `plain`.
  - Batches of 500: the first `replace`, the rest `add`.
  - A warning if a caption track exists.
  - What happens to cues that overlap, are empty or are shorter than a frame.
  - What happens to text that isn't UTF-8.

## Minor findings

7. **§4.6, B-roll:** full-size clips on upper tracks stay "contain". They become a 608-pixel strip with the main video visible above and below. This should at least be in §6. Better: clips that covered the old canvas also cover the new one.
8. **§4.6, height limit:**
   - `NewProjectDialog.qml` contains no 2160.
   - The places are `document.hpp:143`, `schemas/document.schema.json:561`, `evals/support/document.py:33`, and "too tall" (2162) in `tests/fixtures/rejected.json:49`, which would then be accepted and fail its test.
9. **§4.5, only sound:** `SoundFormat` has no control in the dialog.
10. **§4.1 and §4.3, GIF size:** `short_side` 0 means "as the project", but for a GIF it means 360. The project's size can't be chosen, and small projects are enlarged. Let the dialog set `min(360, project)`, and keep 0 as the project's size.
11. **§4.5, remembered options:** `caption_track` is an id of one project. Don't save it, just like the range.
12. **§4.1, `check_options`:** say what happens with an unknown or empty `caption_track`, and which kinds allow SRT and VTT.
13. **§4.3, picture at the end:** the playhead can stand at the project's end, where the preview shows the last frame (`src/engine/preview.cpp:107-109`). `check_options` would refuse it. Limit it to the last frame.
14. **§4.5, size 2160:** a 3840 × 1600 project becomes 5184 × 2160. `h264_videotoolbox` failed to open at that size here; HEVC worked. Limit the longer side for H.264, or offer only sizes that work.
15. **§4.4, round trip:** `read_captions` removes `<…>`, and an empty line ends a cue. So "a <b> c" or a text with an empty line doesn't come back. Escape `&`, `<` and `>` in VTT, drop empty lines, and limit the claim.
16. **§4.4, side file:** "replaced without asking, like the video itself" is doubtful, because the video goes through a save dialog. A corrected `.srt` could be lost. Ask first.
17. **§4.8, case table:** the runner checks only `tracks`, `layout`, `created_ids` and `properties`. It can't check project size or font size, and has no undo. Extend the format, or put these in `operations_test.cpp` and `project_test.cpp`.
18. **§4.5, opening the dialog:** `begin()` opens the file dialog at once (`ExportDialog.qml:16-20`). Say that this goes.

## Claims that hold

- The drawer fills any target and paints text for the target's size (`frame_drawer.mm`, call of `text_part`). The "check" in §4.2 is already answered.
- The text cache includes the canvas size.
- `placement_of` crops "cover" before moving, as described.
- `operations/` may not include `playback/`; moving `contain_rect` works, since `divide` is already in `document/`.
- All named encoders, muxers and filters are in the FFmpeg build. MP3 is not.

## Test values recalculated

**None were wrong:**
- `output_size`: 1280 × 720, 720 × 1280, 854 × 480
- `contain_rect`: 1080 × 608; scales 316 and 178
- Font 64 → 43
- 60 frames and 48,000 samples
- 3,661,001 ms = 01:01:01,001; the first cue from 2000 is 0-500
- GIF: 15 frames of 60 or 70 ms (tried with the `ffmpeg` command)
- ProRes: tag `apch` from `p210le` (tried the same way)

## Not checked

- No build or test run, and nothing played in QuickTime, a browser or another editor.
- The HEVC quality numbers, the 1.7 s and 0.6 s timings, and the GIF size of about 1 MB.
- Memory use and speed of long exports.
- Plan 23 beyond the parts this spec uses.
- My encoder trials used Homebrew's FFmpeg 9.1, not the app's own build.
