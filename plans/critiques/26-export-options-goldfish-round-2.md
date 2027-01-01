# Goldfish review of plan 26, round 2

**Reviewed:** working-tree file `plans/26-export-options.md`, git blob `f66008bf3d11e1832689b76d2d0736e282cb07e8`, on commit `a387558` with the uncommitted changes of other work, 2027-01-01. I am a fresh reader: I know nothing of the discussion behind the plan. I read round 1 only after my own findings were written down and fixed.

**Scope:** the whole plan, checked against the code after plans 21, 22 and 23. The app was not built and no test was run. I recalculated the expected values, and tried a few FFmpeg claims with the command-line tool (version 9.1, the same as the app's library) outside the repository.

## Verdict: changes needed

Nothing blocks the whole plan. Five findings should be fixed first, because following the text literally gives a wrong result or leaves a real choice open. Each needs only a few sentences.

| Severity | Number |
|---|---|
| Blocking | 0 |
| Should fix | 5 |
| Minor | 8 |

## 1. Comprehension

**What it does**

- **Export.** Besides today's MP4, the app can write:
  - HEVC and ProRes, in another size and with three qualities;
  - a part of the project, only the sound, a GIF, or one picture.
- **Captions.** The texts of an overlay track can be saved as SRT or VTT beside the video, or as a track inside the MP4. SRT and VTT files can be read and become captions.
- **Size of the project.** One new operation changes width and height later. A menu command makes a vertical copy.

**Main decisions**

- Export options are not part of the document. The defaults give exactly today's export.
- All outputs use the same frames and the same mixer. Only the writer at the end differs.
- Another output size only changes the drawing target. The canvas stays that of the project.
- A new project size fills the canvas: clips get a larger `scale_percent`, not `fit` cover, so that the user can still move the subject into view.
- A scale that an earlier resize gave is recognised, so changing the size several times works.
- A vertical version is a copy of the project file. The agent can resize, but not export.

**Order:** 1 options, sizes, ranges, formats; 2 sound, picture, GIF, caption files, dialog; 3 `resize_project` and the copy; 4 reading caption files; 5 documents.

## 2. Findings that should be fixed

### 1. Captions inside the MP4 get lost when texts overlap (§4.4, `in_file`)

- **What is wrong:** each cue becomes one packet with its duration. A subtitle track in an MP4 shows one sample at a time, so overlapping cues can't be stored like that. Any overlay track can be chosen, and §4.7 says itself that texts may overlap.
- **Evidence:** the invariants allow overlapping texts (`src/document/invariants.cpp:136-150`, only the order is checked). I wrote an SRT file with overlaps into an MP4 with FFmpeg 9.1:
  - cues at 1-3 s and 2-4 s: the first one ended at 2 s;
  - two cues at 5 s: the first got a length of 0.000001 s, so it is never seen.
  - If the muxer has already written the empty sample after a cue, `check_pkt` in `libavformat/movenc.c` moves the next one to after it.
- **If followed literally:** captions disappear or show too short, without any message.
- **Fix:** before writing, cut the time at every start and end of a cue. Each piece becomes one packet with the texts that are visible then, one per line. Add a test with two overlapping cues and one with two cues at the same start.

### 2. The export dialog has no source for what it shows (§4.5, §4.6)

- **What is wrong:** two things.
  - §4.6 says that `canvasWidth` follows the agent's proposal, that the export dialog "goes on showing the saved project's size", and then that `ExportDialog.qml` follows `canvasWidth`. Both can't be true.
  - Only `start(QUrl, QVariantMap)` is named. The dialog also needs the size in pixels, the allowed sizes, the ending, the list of caption tracks, the reason why options are refused, and whether the caption file exists. These are C++ functions or facts of the saved document, and QML can't reach them.
- **Evidence:** the dialog's line reads `session.canvasWidth` and `session.durationMs` (`src/app/qml/dialogs/ExportDialog.qml:35`). `duration()` uses `document()`, the proposal (`src/app/editor/editor_session.cpp:240`), but the export uses `project().document()` (`src/app/background/export_controller.cpp:66`).
- **If followed literally:** with a vertical proposal open, the dialog promises 1080 × 1920 and the file is 1920 × 1080.
- **Fix:** let `ExportController` answer from the saved document: for example `Q_INVOKABLE QVariantMap describe(options)` with `width`, `height`, `duration_ms`, `extension`, `problem` and `caption_file_exists`, and a property with the overlay tracks that have texts. Name the keys of the options map. Strike `ExportDialog.qml` from the list of files that follow `canvasWidth`.

### 3. Which texts get `width_percent` 90 (§4.6)

- **What is wrong:** "Lines that are too wide now: if plan 23 is built, texts without `width_percent` get 90. Otherwise …". Plan 23 is built, so the second half is out of date. What is left can mean "all texts without a width" or "only those that are too wide". An operation can't measure a text, so only the first is possible, but then it also applies to changes that make nothing too wide.
- **Evidence:** `width_percent` exists (`src/document/document.hpp`, `TextWidth`). Line breaking needs Qt's font metrics (`src/engine/drawing/text_painter.cpp:97-111`).
- **If followed literally:** from 1920 × 1080 to 1280 × 720, a title that fills 95 % of the width suddenly breaks into two lines, although only the number of pixels changed. And each such text on a locked track makes the resize fail with `track_locked`.
- **Fix:** say for example: "If the new canvas is narrower for its shorter side than the old one (new width / new shorter side < old width / old shorter side), every text without `width_percent` gets 90." Delete the sentence about 25 letters. Add the value to the cases: font 64 stays, `style.width_percent` becomes 90.

### 4. "Whose picture covered the old canvas" isn't defined (§4.6, `fill` on other video tracks)

- **What is wrong:** the rule decides whether B-roll is enlarged or becomes a strip, but doesn't say how to calculate it. Do position, rotation and opacity count? The existing function can't be used: it is in `src/playback/`, which `src/operations/` may not include, and it also asks for opacity 1 and rotation 0.
- **Evidence:** `covers` in `src/playback/placement.cpp:69-75`; `tests/layers_test.cpp:20`. Rounding matters as well: a 16:9 clip in a 1000 × 562 project is 999 × 562 (`contain_rect`), so it does not cover the canvas by one pixel.
- **If followed literally:** with `covers`' rules, B-roll at 90 % opacity, or any B-roll in a 1000 × 562 or 854 × 480 project, stays a strip in the vertical version.
- **Fix:** "Covered means: the contain size times the scale, plus one pixel, is at least the old canvas in both directions. Position, rotation and opacity don't count." Add a case with the 1000 × 562 canvas.

### 5. Reading a caption file points to things that aren't usable as they are (§4.7)

- **What is wrong:** two references to plan 23 don't fit what was built.
  - "The dialog of plan 23 asks before replacing it": `CaptionsDialog` is the dialog that *makes* captions from speech. It has look, words at a time and the button "Make captions". It can't ask about a file.
  - The look `plain` comes from `style_of`, which is private to `caption_tools.cpp`.
- **Evidence:** `src/app/qml/dialogs/CaptionsDialog.qml:138` and `:156` (the warning is one line of text above "Make captions"); `style_of` is in the unnamed namespace, `src/agent/tools/caption_tools.cpp:129`, and not in the header.
- **If followed literally:** the user who drops an SRT file is asked to make captions from speech, and agreeing replaces the captions with the wrong ones.
- **Fix:** use a `ConfirmDialog` ("This replaces the present captions, also those you corrected.") shown if `session.captions.exist`. Declare a function such as `caption_style(look, position, settings)` in `caption_tools.hpp` and use it in both places. Name the new command of `EditorSession`.

## 3. Minor findings

### 6. Places in the code that aren't named (§4.6)

- `src/operations/describe.cpp`: the line for the history, and words for `size_not_even` and `size_too_heavy` in `plain_message`. Otherwise the user reads "This edit isn't possible: …".
- `src/agent/progress.cpp`: `activity_of` has a line for every tool (plan 30, not committed yet).
- `src/agent/project_view.cpp:110`: in a large project an edit's result has no `settings`, so the agent never sees the new size. `compare_documents` doesn't know the size either; the review card still shows the operation's line.
- `tests/agent_test.cpp:1260` writes the type `IntBetween<16, 2160>` for the height.
- **Fix:** add these four to the step.

### 7. The list of what the case runner can check is out of date (§4.8)

- Since plan 23 a case can have `texts` with fields such as `style.font_size` (`tests/operation_cases_test.cpp:104-113`, `tests/cases/AGENTS.md`). So font sizes and `width_percent` belong in `resize_project.json`. Only the size of the project can't be checked there.
- **Fix:** correct the sentence, and keep only the size in `tests/operations_test.cpp`.

### 8. `check_options` has no tests (§4.8)

- It has about eight rules, and the table names none of them.
- **Fix:** one table-driven test: GIF of 60 s and of 60 s and a frame, `in_file` with ProRes, SRT with a GIF, a track without texts in the range, H.264 at 5184 × 2160, a range behind the end, and a picture at the project's end (the last frame, no error).

### 9. Small values are left open (§4.5, §4.6)

- "Names the largest size at this frame rate": of which shape? Suggest: the largest even size with the shape that was asked for.
- "Make a wide copy…": the size isn't given. Suggest 1920 × 1080. Say also which entry a square project shows.
- The list 16:9, 9:16, 1:1, 4:5 "with the project's shorter side": with 3840 as the shorter side (possible after the limit is raised), three of the four are over the limits. Say that these are switched off.
- The size list has no 360, but the GIF "offers 360".
- **Fix:** one clause for each.

### 10. How the copy is opened and resized (§4.6)

- `AppController::duplicate` returns nothing, so QML can't know whether to open the copy (`src/app/app_controller.cpp:78`). Opening it closes the present project, and that must go through `window.leave`, because an export may be running (`src/app/qml/Main.qml:40`). `EditorSession` needs a command for `resize_project`, also for the inspector; it isn't named.
- **Fix:** name the two: for example `AppController::duplicateResized(file, width, height)` and `EditorSession::resize(width, height, fill)`.

### 11. The caption file beside the video (§4.4)

- It isn't said when it is written. If it comes first, a cancelled export leaves a new SRT next to the old video, or has replaced one that was corrected by hand.
- **Fix:** write it to `.part` too, and rename it after the video.

### 12. The prompt says that cropping isn't supported (§4.6, the agent)

- `src/agent/prompts/system_v4.md` lists "cropping" among the things for which the agent must call no tools. "Crop this to 9:16" is a usual way to ask for a vertical video.
- **Fix:** change the entry to "cropping a single clip", and add one such wording to the evaluation or its prompt line.

### 13. Much smaller output may flicker (§2 point 3, §4.3)

- The drawer samples with plain linear filtering and no smaller copies of the picture (`src/engine/drawing/frame_drawer.mm`, `newSampler` with `QRhiSampler::None`). Below half the size it skips pixels: 4K footage in a 480 or 360 output uses only a part of them. Fine lines can flicker, above all in GIFs. I didn't measure this, and today's export of 4K footage in a small project has it as well. The test at exactly half size wouldn't show it.
- **Fix:** add to the checks by hand: a 4K clip with fine lines as GIF and at 480. If it flickers, draw at twice the size and make it smaller.

## 4. What I checked and found right

- **Numbers:** 1280 × 720, 720 × 1280, 854 × 480; 608, 316 and 178; the way back to 100; 562 to 1000; font 43; 60 frames and 48 000 samples; 15 GIF frames with delays of 6 or 7 hundredths; the times in the SRT example; 0-500 with `from` 2000. 3840 × 2160 at 60 fps is exactly `kMaxPixelRate`.
- **Limits:** `h264_videotoolbox` refused 5184 × 2160 and took 3840 × 3840 and 2160 × 3840; HEVC took all three.
- **Build:** the app's FFmpeg has the encoders, muxers and filters that are named. ProRes HQ from `p210le` gives the tag `apch`.
- **Code:** `validate_document` really doesn't check even sides and the pixel rate, and `parse_document` does. `canvasWidth` is `CONSTANT` and reads the saved project. `FrameDrawer`, `text_part` and the effects follow the target's size. `refresh()` sends `documentChanged`, also for a proposal. `add_captions` takes 500 at a time, and its limits are 200 letters and 3 lines. `app/` may include `agent/` and `export/`.

## 5. Readiness per step

| Step | Could I start now? | What I would have to ask | Findings |
|---|---|---|---|
| 1 Options, sizes, range, formats | yes | none | minor 8 |
| 2 Sound, picture, GIF, caption files, dialog | after findings 1 and 2. The sound, picture and GIF writers and the SRT/VTT functions can start now | How are overlapping texts stored in the MP4? Where does the dialog get its facts? | 1, 2; minor 9, 11, 13 |
| 3 `resize_project`, vertical copy | after findings 3 and 4 | Which texts get a width? What counts as covering? | 3, 4; minor 6, 7, 9, 10, 12 |
| 4 Reading caption files | after finding 5; plan 23 is built, so nothing else blocks it | Which dialog asks? | 5 |
| 5 Documents | yes, at the end | none | none |

## 6. The proposals of §6

All four are clear enough to be decided. I don't decide them.

| Proposal | What depends on it |
|---|---|
| 1. A vertical version is a copy | The menu entry in step 3 and one entry in `DECISIONS.md`. `resize_project` is needed either way. |
| 2. Changing the size crops (`fill`) | The default of `clips`, most cases of step 3, the prompt and the evaluation. The user should know that B-roll which didn't fill the old picture, and clips with an animated scale, are not enlarged. |
| 3. The agent can't export | One sentence of the prompt. |
| 4. No MP3 and no AV1 | The lists in the dialog. Nothing else. |

No finding needs a decision by the user before it can be fixed. Finding 3 changes how existing titles may break, so the user may want to see that rule together with proposal 2.

## 7. Check of round 1's findings

| Round 1 | Answered? |
|---|---|
| 1 Project that no longer opens | yes |
| 2 Distorted proposal | yes for the preview; the sentence about the export dialog contradicts the next one (finding 2) |
| 3 `fill` works only once | yes; I recalculated the sequence |
| 4 Locked tracks | yes |
| 5 Sample description of `mov_text` | yes; overlapping texts are a new problem (finding 1) |
| 6 Call to `add_captions` | mostly: style, groups, short cues and encoding are there. The dialog named for the warning is the wrong one, and the style function is private (finding 5) |
| 7 B-roll | yes in substance; "covered" needs a definition (finding 4) |
| 8 Places of the height limit | yes; one more in `tests/agent_test.cpp` (minor 6) |
| 9 Control for M4A or WAV | yes |
| 10 GIF size | yes |
| 11 Remembered track | yes |
| 12 `caption_track` and kinds | yes |
| 13 Picture at the end | yes |
| 14 H.264 over 4096 | yes; confirmed by trying it |
| 15 Round trip | yes |
| 16 Existing side file | yes; when it is written is open (minor 11) |
| 17 What the case runner checks | yes at the time, out of date since plan 23 (minor 7) |
| 18 `begin()` | yes |

## 8. Not checked

- No build or test, and nothing played in QuickTime, a browser or another editor.
- The HEVC quality numbers, the timings, and the size of GIFs.
- My trials used Homebrew's FFmpeg 9.1, not the app's own build.
- How flicker at small sizes really looks (minor 13).
