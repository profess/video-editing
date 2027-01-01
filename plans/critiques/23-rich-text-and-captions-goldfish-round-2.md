# Goldfish review of plan 23, round 2

**Reviewed:** working-tree file `plans/23-rich-text-and-captions.md`, git blob `d4677aa48c4c3202913c125d7f9e368fa50ce77a`, on commit `b517321`, 2026-12-30, by a fresh agent that read round 1 only after its own findings.
**Scope:** the whole plan. Nothing was built or run in the repo.

**Status of the findings:** all are worked into the plan. No round has reviewed those changes.

---

# Goldfish round 2: plan 23

**Verdict: changes needed.** The design fits the code, and every worked test value is right. Six points would lead to wrong behaviour or a follow-up question. All six can be fixed in the text.

**Reviewed:** `/Users/markseeliger/Desktop/Coding/video-editing/desktop/plans/23-rich-text-and-captions.md`, git blob `d4677aa48c4c3202913c125d7f9e368fa50ce77a` (working tree, on `b517321`). Nothing was built, run or changed in the repo.

## 1. Comprehension

1. Texts get optional style fields: font, outline, shadow, box, free place, rotation, line breaks and movements. A field is absent at its usual value, so old projects keep their JSON and pixels.
2. `scene_at` works out the movement and the word being said. `paint_text` makes the image, and the GPU applies opacity, scale, rise and rotation, so a moving text isn't repainted.
3. Movements (`enter`, `leave`) are part of the style. They last at most 250 ms and multiply with keyframes.
4. A caption is an ordinary `TextItem` with `words`, times counted from the text's start. It sits on the one overlay track marked `captions: true`.
5. `fit_words` keeps the word times valid when a text is changed or trimmed.
6. There are five new edits (`add_captions`, `set_text_style`, `split_text`, `join_texts`, `replace_in_texts`) and one read tool (`find_texts`).
7. `plan_captions` groups transcript words by fixed rules and returns ordinary operations. The agent tool `make_captions` and the window's dialog share it, and each use is one undo step.
8. Captions aren't live. They are made again after cuts, and corrections are lost then.
9. By default, vertical videos get `highlight` with 3 words and others `plain` with 4.
10. The model sees only a summary of the caption track and reads the texts with `find_texts`.
11. In the window, `S`, join and paste properties also work on texts, and several selected texts can be restyled at once.

## 2. Blocking findings

**B1. Captions leak into the prompt for "Revise" (§4.6). Verified.**
- The list of places to leave captions out omits `src/agent/prompts/revise_prompt.cpp:22-34`. That code writes the full params of up to 50 earlier operations into the prompt, and `src/app/conversation/conversation.cpp:52` passes them in.
- **Example:** in Plan mode, "Add captions", then Revise "make them bigger". One 4-word caption is about 200 bytes of JSON, so one request of 500 is about 100 KB. The maximum of 5000 is about 1 MB, and the model call would fail.
- **Fix:** in `operation_lines`, write `add_captions` as its count, first and last time, mode and style. Shorten `text_ids` of `set_text_style` the same way. Name `evals/support/revise_prompt.py`, which mirrors this file, and add a test.

**B2. The token fallback in §5 will certainly apply, and it contradicts §4.1, §4.7 and §4.8. Schema form verified, size estimated.**
- The patch gets 21 new fields. In the present schema form (`tests/fixtures/agent_tools.json`) that is about 3,100 to 3,400 characters, or roughly 900 tokens per copy.
- `add_text`, `update_text`, `set_text_style` and `add_captions` each hold a copy. The first two alone pass the limit of 1500.
- The fallback then undoes "`TextStylePatch` gets the same fields" and the fixture changes. It also breaks the single-text panel, because `changeText` sends `update_text` (`src/app/editor/editor_session.cpp`). It doesn't say what `add_captions` keeps, although `plan_captions` needs the new fields there.
- **Fix:** decide it now. Today's four-field patch stays for `add_text` and `update_text`, so their fixtures don't change. A full patch goes to `set_text_style` and `add_captions`. The window always styles with `set_text_style`.

**B3. Bad word times from the model end the whole run (§4.4, §4.5). Verified.**
- The only new rule for `words` is their number. Order, overlap and duration are checked only in `validate_document`, which throws `InvariantViolation`.
- `ToolRunner::run` catches only `OperationError` (`src/agent/tool_runner.cpp:66-72`). The exception reaches `agent_controller.cpp`, and the user reads "The agent failed. Nothing was changed."
- **Example 1:** `add_captions` with `duration_ms` 500 and a word at 400-600.
- **Example 2:** `join_texts` on A 0-1000 and B 500-1500, both with words. Texts may overlap on a track, so the joined words overlap.
- **Fix:** add an `OperationError` rule `words_invalid` with field `captions.<i>.words.<j>`. For joins, limit each word to begin no earlier than the one before ends, or drop `words`. Add a case for both.

**B4. The rule for languages without spaces can't be built as written (§4.6). Verified.**
- `is_spaced` is file-local in `src/analysis/transcript.cpp:56`, and `tests/layers_test.cpp` doesn't let `agent` include `analysis`.
- The prescribed input, `map_to_timeline(track).words()`, has no language or file. The language is in `TranscriptData` per file, and one track can mix files.
- **Fix:** move `is_spaced` to `src/footage/tokens.*`. Say that `Sentence` in `TimelineFootage` carries whether its language uses spaces, and that a caption never mixes the two kinds. Also add `。`, `！` and `？` to the sentence ends, or these languages never break at a sentence.

**B5. The prompt overrides the user's decision 4 (§4.6 against §6.4).**
- §6.4 says that others start with `plain` and 4. The prompt text tells the model "5 to 8 with `plain` for long ones".
- **Example:** "Add captions" on a 20-minute 16:9 video gives 5 to 8 words from the agent, but 4 from the dialog.
- **Fix:** "Leave out `look` and `max_words` unless the user asks for something else; the app chooses." Add this to the check of the first evaluation case.

**B6. A proposal with captions can hardly be reviewed (§4.6, §4.7). Verified.**
- `compare_documents` lists every new and removed text. `ReviewCard.qml` shows them all in a plain `Repeater`, above the Apply button.
- **Example:** 3000 spoken words in `highlight` give about 1000 rows to scroll past. Making captions again gives about 2000.
- **Fix:** in the comparison, sum up the caption track: "412 captions added", "412 removed", "3 changed". Add it to step 4 with a test.

## 3. Smaller findings

**S1. A present test isn't covered (§4.6, §4.8).**
- §4.6 says that only `cut_silences` and `cut_fillers` keep `{ranges, removed_ms}`. `SplitsAtShotsByRule` (`tests/agent_test.cpp:960`) expects `"removed_ms": 0` for `split_at_shots`.
- **Fix:** say that all three keep their answer.

**S2. Values that pass the patch but not the document (§4.1, §4.6).**
- `width_percent` takes 0 and 10 to 100, but nothing says what 5 does. If the patch range is 0 to 100, the document's type throws no `OperationError`, with the same result as in B3.
- `0.05u` is under the font minimum of 8 for canvases under 160 px.
- **Fix:** 1 to 9 is `value_out_of_range`. Font sizes are rounded and at least 8.

**S3. Ids of split and join aren't stated (§4.5).**
- The case tables check `created_ids`.
- **Fix:** the first part keeps its id and the second gets a new one. A join keeps the first text's id and creates none.

**S4. A title can still reach the caption track (§4.5).**
- This happens by `update_text` with `track_id`, by a drag (`text_drag`), or by `add_text` with that id. The title then vanishes from the agent's view, and the next `replace` deletes it.
- A caption moved off the track survives `replace` and doubles.
- **Fix:** refuse moves on and off the caption track, or state that this is accepted.

**S5. The summary and the outline contradict each other (§4.6).**
- `outline_of` counts from the listed items, so a caption track would show `count: 214` and `item_count: 0`.
- The key for counted changes isn't named.
- **Fix:** no `item_count` for caption tracks, and `changed_captions` in `changes`.

**S6. "Remove the captions" will first fail (§4.5).**
- The description of `delete_track` says that a non-empty track needs `force=true`, and the agent is refused with `force` (`src/operations/edits/tracks.cpp`).
- **Fix:** allow both forms on the caption track, and say so in the description.

**S7. Two drawing tests need more detail (§4.8).**
- The 1500 px text turned by 90° fits only at `center` (210 to 1710). At the default `bottom` its middle is near 1770, so one end lies outside the canvas.
- "Count the calls of `paint_text`" has no place to count: it is a free function, and the drawer's state is private.
- **Fix:** name `center`, and name a counter.

**S8. `eval_agent` has no footage (§4.6).**
- `run_once` passes none, and `Case` has no field for it. Cases 20 and 21 need made-up transcripts, and case 21 also silences.
- **Fix:** say so. Update "19 requests" in the file and in `evals/AGENTS.md`.

**S9. The risk row about later cuts says too little (§5).**
- Texts that start inside a removed range stay where they are (description of `remove_ranges`).
- **Example:** cut 10-20 s. The captions from there stay, and those from 20 s on move on top of them.
- **Fix:** keep decision 1, but say this in the risk row and the prompt.

**S10. Limits in the window (§4.7).**
- More than 500 selected texts fail in `set_text_style`, and more than 20 fail in `join_texts`.
- "Captions…" must be off while a proposal is shown, because `edit()` does nothing then.
- **Fix:** split into requests of 500 in one group, set `can.join` to false above 20, and add `can.captions`.

**S11. `replace_in_texts` over all texts with a locked track (§4.5).**
- It isn't said whether locked tracks are skipped or refuse the edit.
- **Fix:** refuse only if a locked track has a match.

**S12. `pop` on a text wider than the canvas (§4.2).**
- The image is limited to the canvas and then drawn at half size, so cut edges show for a moment.
- **Fix:** with `pop`, use the area for scale 0.5, as `visible_area` does.

**S13. Translating more than 200 captions (§4.6).**
- `find_texts` gives at most 200, and the first `add_captions` with `replace` deletes the rest before it is read.
- **Fix:** the prompt says to read all pages first.

## 4. Round-1 findings

| Finding | State |
|---|---|
| 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 | resolved (rests of 1, 4, 5 and 7 in S4, S7, S2, S3 and B3) |
| 2, project view | the places it named are resolved; the revise prompt is still missing (B1) |
| 16, remove captions | the rule is there, the description isn't (S6) |
| 17, grouping | last caption resolved; the language rule can't be built yet (B4) |
| 18, tool answer | resolved for two tools; `split_at_shots` came later (S1) |

## 5. Values checked

- **All rows of §4.8 are right.** I recalculated them with a script: both `break_lines`, 810/910/1010, 162 px, frame 80, both fades, `rise` 0.0125 and 13.5 px, `pop` 1, `type` 5, the grouping table with its words, and the three `fit_words` examples.
- **Counts are right.** Tools beyond the web app's go from 11 to 17 and from 19 to 25 and 26. New evaluation cases are 20 to 22, and only case 11 failed in the last run. There are 12 fonts.
- **The formula for the box works:** 50 % opacity must round up to alpha 128, today's value.
- **Font files** of all 11 families are on this Mac. How Qt resolves the names wasn't checked.

## 6. Readiness

| Step | Start now? | Needs first |
|---|---|---|
| 1 Style, drawing | no | B2; S2, S7 |
| 2 Movements | yes, after step 1 | S12 is optional |
| 3 Document, operations | no | B2, B3; S3, S4, S6, S11 |
| 4 `make_captions`, agent | no | B1, B4, B5, B6; S1, S5, S8 |
| 5 Window, documents | no | B2; S10 |

**Not checked:** builds, tests, playback speed, the look of the styles, real token counts, macOS 13, and right-to-left text.
