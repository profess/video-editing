# Goldfish review of plan 21, round 1

**Reviewed:** working-tree file `plans/21-effect-list.md`, git blob `01117c7063fa00326cc95af284092d27b862a2b4`, on commit `e497c9c`, 2026-12-30, by a fresh agent that got only the path of the plan and the review rules.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish review: plans/21-effect-list.md

**Overall verdict: passed.** I found nothing blocking. Findings 1 to 4 should go into the text before implementation. Each is a one- or two-sentence fix, but without them two implementers would build different things or skip a check.

| Step | Verdict |
|---|---|
| 1 Document, table, drawing | ready; fix finding 1 |
| 2 The other 22 effects | ready; fix finding 2 |
| 3 `set_effects`, agent | ready; fix finding 4 |
| 4 Window | ready; fix finding 3 |
| 5 Measurements, documents | ready |

## Phase 1: documents only

### Comprehension

- **Goal:** a clip on a video track has up to 8 of 25 effects, in a chosen order. The user and the agent can both edit them, and preview and export match.
- **Stored:** an optional `Clip.effects` list. Each entry has a type, `enabled`, and up to four whole numbers (amount, size, angle, hue). Usual values and empty lists are absent. The schema version stays 2.
- **One table:** `src/document/effects.*` holds limits, usual values, labels, shader codes and pass counts for everyone.
- **Operation:** `set_effects` takes 1 to 500 clips and is all or nothing.
  - `add` replaces the first effect of the same type as a whole, or appends.
  - `replace` sets the whole list.
  - `remove` works by type.
  - New rules are `setting_not_available` and `too_many_effects`.
- **Drawing:**
  - The clip goes into a transparent RGBA16F texture of canvas size, at opacity 1.
  - Each effect then draws from texture to texture with one shader.
  - The result goes into the main pass with the clip's opacity.
  - Clips without effects are drawn as today.
  - Preview and export each copy the effects into `LayerPicture`.
- **Agent:** a tool description built from the table, effects visible in the project view, a new prompt part and three evaluation cases.
- **Window:** an Effects section with a switch, up, down, remove, sliders and an "Add effect" menu. Each change sends the whole list.
- **Order:** drawing with 3 effects, the other 22, operation and agent, window, measurements and documents.
- **Left out:** time ranges, masks, keyframes on effects, effects on texts, tracks or the project, LUTs, curves, presets, live preview while dragging.

### Critic

Findings 1, 2, 4, 6 and 7 came from the documents alone. The code confirmed them or added detail.

### Readiness: questions I would have to ask

- **Step 1:** How do I see an effect in the real window before `set_effects` exists?
- **Step 2:** How do `sharpen` and `edges` treat transparent neighbours?
- **Step 3:** What does `add` do with the same type twice in one call?
- **Steps 4 and 5:** none.

I could answer each with a sensible guess, so I don't count them as blocking.

## Phase 2: findings

### Blocking

None.

### Worth fixing first

**1. Step 1's stop condition has no way to be carried out (§4, §5).**
- **Problem:** §5 ends step 1 with a look at the real window, to test the main technical risk. The operation comes in step 3, the panel in step 4 and `--effects` in step 5. The check could be skipped.
- **Evidence:** the project file stores the document as JSON text (`src/project/project_file.cpp:27`, table `history`), so a workaround exists.
- **Fix:** add to §5: "For this, put `effects` into the newest `history.document` of a throwaway project with `sqlite3`, or set them temporarily in `Preview::current`. Look at blur and glow, paused and playing."

**2. `sharpen` and `edges` are undefined at transparent edges (§4.1, §4.3).**
- **Problem:** §4.1 defines `c` without premultiplied opacity. §4.3 says effects with several samples average the stored, multiplied values. Taken together, the picture's border gets a bright line.
- **Calculation:** take grey 0.5 at a straight edge with 3 of 8 neighbours transparent. The mean is 0.3125. At the usual amount of 40, the result is 0.5 + 0.6 × 0.1875 = 0.61.
- **Impact:** this affects every small clip and every clip with bars at the sides. `edges` would draw a frame around them.
- **Fix:** "`sharpen` and `edges` divide each sample by its opacity; a sample with opacity 0 counts as the pixel itself. The pixel's opacity stays, and the result is limited to 0 to 1 before it is multiplied again."
- **Test to add:** `sharpen` leaves a plain picture that is smaller than the canvas as it is.

**3. The effect rows would be rebuilt while playing (§4.6).**
- **Problem:** `selectionChanged` fires at every playhead change if the selected clip has keyframes (`src/app/editor/editor_session.cpp:138`). A `Repeater` over `item.effects` gets a new list each time and recreates all its rows. A slider being dragged would be lost, and up to 8 blocks would be rebuilt for every picture.
- **Fix:** "The `Repeater`'s model is the number of effects. Its rows read `panel.item.effects[index]`, so that they survive `selectionChanged`. The same goes for the sliders in a row."

**4. `add` with the same type twice in one call (§4.4).**
- **Problem:** read one after another, the second replaces the first and one is lost without notice. Read the other way, both are added.
- **Fix:** "The given effects are applied one after another, so of two with the same type only the last stays. Use `replace` for two of a type." Say this in the tool description too, and add a case.

### Minor

**5. Two existing tests will fail and aren't mentioned (§4.7).**
- They count the tools: `tests/operations_test.cpp:167` (`expected.size() + 4`) and `tests/agent_test.cpp:201` (`expected.size() + 11`).
- **Fix:** list both; they become 5 and 12.

**6. `does_nothing` and `mirror` (§4.2).**
- `values_of` gives 0 for settings a type lacks. A simple "amount is 0" check would therefore always drop `mirror`. The drawing tests build `LayerPicture` themselves and wouldn't notice.
- **Fix:** "an amount of 0, if the type has an amount". Test in `playback_test` that `mirror` is in the layer.

**7. Usual values can't change after release (§4.1, §4.8).**
- They are absent from the file, so a new usual value would change existing projects.
- **Fix:** add to "To add an effect later" and to the Gotchas: "Once released, usual values and formulas don't change, and limits only widen."

**8. The case table can't show two of the things asked of it (§4.7).**
- The view in §4.4 shows usual values too, so a case can't tell whether they were stored. Only the normal-form invariant catches that.
- After a refusal the runner returns at once and doesn't look at the document (`tests/operation_cases_test.cpp`, the `catch` block).
- **Fix:** put both checks into `operations_test.cpp`.

**9. The place of the clip lookup in the order of checks (§4.4).**
- `clip_not_found` and `track_locked` aren't in the table that says "Checks in this order".
- **Fix:** add a row for `find_clips` before `property_not_applicable`.

**10. A wrong comment in the shader block (§4.3).**
- `values` says "amount and size from 0 to 1", but five effects have amounts down to −1.
- **Fix:** "amount from −1 to 1, size from 0 to 1".

### Claims that hold

- **Both places that fill `LayerPicture`** are named correctly: `src/engine/preview.cpp` and `ExactPictures::get` in `src/export/export_video.cpp`. The playback test's `video_item.cpp` also builds one, but needs no effects.
- **`prepare` has exactly the three callers named,** and each has the command buffer outside a pass.
- **The updates reasoning is right:** `prepare`'s batch is only applied when the main pass begins.
- **Existing helpers fit:** `draw_image` works with a `WorkPicture` as described, and today's pipeline already blends multiplied colours.
- **Copying is safe:** `piece` copies the whole clip, `mark_split` leaves other fields alone, and `compare.cpp` compares JSON.
- **`source_ms` is already calculated** in `TrackScene::layer`.
- **Opaque stays opaque:** clamped samples keep a covering picture opaque, so stopping at `covers()` stays correct.
- **`check_params` accepts only `[T, null]`** for `anyOf`, as §3 says.
- **Small facts:** `generic()` has no list support yet, `ClipProperties.qml` has 427 lines, `x.svg` exists and the chevrons don't, there are 13 evaluation cases now, and all catalog IDs in §4.1 exist.

## Test values recalculated

I recalculated every colour in the §4.7 table from the §4.1 formulas with a separate script. This covered grey and red, all 13 rows and both chained rows. **None were wrong.**

- `posterize` 80 on grey gives 146. Skipping it is right, because 128/255 × 8 = 4.02 lies next to a step.
- The size of a 4K work picture (66.4 MB) is right.
- The number of work pictures (blur 2, glow 3, one more per further clip) is right.

## Not checked

- I built and ran nothing: no shader, no Qt pass, no test, no evaluation.
- Not verified: speed and memory at 4K, how the effects look, the 900-token limit of the description, and whether the small and large renderings differ by less than 3.
- I didn't recount the catalog's totals (424, 352, 75).
- I didn't read plans/critiques or the plans of the other stages. The proposals in §6 are left to the user.
