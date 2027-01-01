# Goldfish review of plan 31 (cut out persons) and plan 29 §4.8a (masks on a stabilised clip), round 2

| | |
|---|---|
| Files | (a) `plans/31-cut-out-persons.md`; (b) `plans/29-files-from-originals.md`, only §4.8a and what refers to it (step table, §5, §6; plan 28 §4.5). Working tree |
| `git hash-object` | (a) `9b22849914b7af2ab1b790a7f3a30a5f09ed1d69`; (b) `26be4e0854f58457771908101a21bb165e0ec299`; both the same at the start and at the end |
| Date | 2027-01-01 |
| Reviewer | A fresh reader without memory of the design discussion. Nothing was built, no test or model was run. Plans 28 and 29 (neither is built) are taken as the contract. Round 1 was read only after the own review. |

## Verdict

| Scope | Verdict | Could I start now? | Blocking | Should fix | Minor |
|---|---|---|---|---|---|
| (a) Cutting out persons | **Passed** | Step 0 now; steps 1 to 4 when the prerequisites are built | 0 | 1 (A1) | 4 (A2 to A5) |
| (b) Masks on a stabilised clip | **Passed** | Yes, when part 1 of plan 28 and `set_processing` are there | 0 | 0 | 2 (P1, P2) |

A1 should be written into the spec before step 3 of plan 31. It needs no decision by the user.

## 1. Comprehension

**(a) For the user.** A clip's mask, or the mask of one of its effects, can have the shape "Person". On the clip it removes the background, so the tracks below show through. On an inverted blur only the background is blurred. A grey video with the outline is made in the background, from exactly the picture file that is shown: the original, or the made (stabilised, cleaned) picture. Outline and picture are used only as a pair. Until the outline is there, a cut-out clip isn't shown at all, and a limited effect is left out while its clip is shown. The export waits, and after a failure it refuses until the mask is removed. If nobody is in the picture, the mask stays and the block says so. Photos, one of several persons, a person within an area, and text behind a person aren't included.

**(a) For the agent.** No new tool. `set_mask` takes the single area `{"shape": "person"}`. "Remove the background" is no longer unsupported. It can't check the result, because `view_frames` shows the original, and must say so.

**(a) Order of work.** Step 0 is a trial on five clips, and the user chooses between `balanced` and `accurate`; if both are bad in two clips, the work stops and the user is asked. Each outcome has a rule.

**(b)** Stabilising shifts and enlarges the picture, while masks are measured in the original. So one clip can't have both stabilising and a mask with several places or with `searched`. `set_processing`, `set_mask` and `copy_properties` look at the result and refuse as a whole, naming all clips concerned; switched-off effects count. `blur_faces` instead leaves stabilised clips out and names them. `follow_face` works, with a note. Masks that stand still are allowed; the prompt tells the agent to make them larger. Whichever of `set_processing` and part 1 of plan 28 comes second builds it; what concerns faces comes with the second of `set_processing` and part 4. The three places that say this agree.

## 2. Should fix

### A1. Plan 31 §4.5: after every jump the new picture is drawn with the old outline

The spec asks the outline "for the time of the picture that is **shown**, not for the one wanted", and also says "`want` with the same look ahead as the picture". It doesn't say which time `want` gets. Today `want` (what to decode) and `picture_at` (what to take) get the same time, so the literal reading gives both the shown time.

**Case:** paused at 2 s, the person stands on the left. The user clicks at 8 s, where the person stands on the right.

1. The picture of 8 s isn't decoded yet. `picture_at` gives the one of 2 s, so the outline is asked for 2 s, which it has.
2. The picture of 8 s arrives. Only now is the outline of 8 s asked for. Until it is decoded, `PictureStore::closest` gives the one of 2 s, with `exact = false`.
3. Something was decoded of both, so by the spec the frame is complete and is drawn: the picture of 8 s cut with the outline of 2 s. The background shows on the left, and the person on the right is gone.

This happens at every jump, and while scrubbing the outline always runs one step behind. The same can happen while playing when the outline is the late one of the two; the test "also while the picture is late" covers only the other direction.

**Fix:**

- `want` of the outline gets the **wanted** time (moved by `starts_at_ms`), at the same moment as the picture's `want`. `picture_at` gets the time of the picture that is shown. The 32 pictures leave enough behind the playhead for a picture that is late.
- If the outline at hand isn't `exact` for the picture that is shown, it counts as "nothing decoded yet": the frame isn't complete and the last one stays. An old outline is never used with a new picture.
- Test: the numbered pictures of §4.9, with a jump over several seconds while paused, and with the outline held back: no complete frame shows picture n with an outline other than n.

## 3. Minor

- **A2. Plan 31 §4.3, §4.5: an outline that can't be opened or decoded in the preview.** The table has the case for the made picture, not for the outline. Say: it counts as missing (layer or effect left out, frame complete) and its error is shown as for a picture. For the clip's block: `find` still finds the file, so neither "Preparing" nor a failure would appear, and nothing makes it again. Simplest: the damaged file is deleted, so that it is made again.
- **A3. Plan 31 §4.2: the `field` of `check_person` isn't given per caller.** The case tables compare it. §4.8a of plan 29 gives its fields; do the same here, for example `clip_ids` in `set_mask`, `parts` in `copy_properties`, `asset_id` in `replace_clip`. The message "c1 would be a photo with a person mask; remove the mask first" fits only the last; for `set_mask`: "c1 shows a photo; only videos can have a person mask".
- **A4. Plan 31 §4.4: the check of free disk space** (plan 29 §4.2) needs an expected size. It gives numbers only for pictures at 4K and 1080p. Write down one for the outline from step 0.
- **A5. Plan 31 §4.1: the five clips have no HDR clip.** Vision was measured only with made-up pictures, and phone videos in HLG come as 10 bits (P010). Make one of the five a phone clip in HDR, so that the kind of input is tried before step 2.
- **P1. Plan 29 §4.8a, "By how much": "at most" isn't quite true.** The calculation (enlargement plus shift: `(z − 1)/2 + (z − 1)/2 = a/4`) is right for shift and turning. But §4.6 also corrects the *size* from picture to picture, and a correction that enlarges isn't limited by the edges. With 5 % on top at strength 50 the picture is 1.18 times as large, and a thing at the edge can move by about 18 % instead of 12.5 %. Write "about" or "usually at most", also in the prompt's first sentence ("by up to about").
- **P2. Plan 29 §4.8a, window and prompt: two small gaps.**
  - The line "Check the areas of effects: the picture moves" would also appear for an effect with a person, because such a mask doesn't "move". Its outline is right, so leave it out there (one clause, in plan 31 §4.8).
  - The note on a followed face comes only if the clip is stabilised *before* `follow_face`. For the other order, add to the prompt's first sentence: "a clip that follows a face can also be off after stabilising".

## 4. Findings of round 1

| Finding | State |
|---|---|
| B1 identity of the third file | Resolved: §4.3 (recipe, name from the original, `from`, order, pairs, all three cases, `starts_at_ms`) |
| B2 an area without places | Resolved: §4.2, §4.5 (`MaskNow.person`) |
| B3 `text_behind_person` | Resolved by leaving it out, decided by the user; the reason is in §1 |
| B4 not ready, failed, nobody | Resolved: §4.4 no. 5, §4.5, §4.8, §6 |
| B5 when the rule is needed | Resolved: plan 29 §4.8a, step table, §5; plan 28 §4.5 says the same |
| B6 the refusal isn't specified | Resolved: rule code, fields, messages, many clips, `blur_faces`, switched-off effects, window |
| S1 following a face is off by more | Resolved for stabilising first; the other order is left (P2, minor) |
| S2 masks that stand still | Resolved with the prompt and the line in the window instead of a note in the answer |
| S3 the second decoder | Resolved for `keep_only`, `in_use`, `prepare_upcoming` and "missing" against "not decoded yet". The rule for the moment leaves A1. "Three decoders" fell away with B3. |
| S4 formula for the place | Resolved: §4.6; checked against `placement_of` (flips, cover) and the conversion of limited range |
| S5 cuts, input, vertical, gate | Resolved: §4.1, §4.4 |
| S6 photos | Resolved: §4.2, in all three operations |
| S7 person and crop | Resolved: only as the single area; the reason is in §3 |
| S8 agent | Resolved: §4.7, with both evaluations |
| S9 tests | Resolved, apart from the test in A1 |
| M1 prerequisites | Resolved: steps 1 and 5 |
| M2 "waits" and "refuses" | Resolved: §4.5 |
| M3 times | Resolved: §3, §4.1 |
| M4 `VNGeneratePersonInstanceMaskRequest` | Resolved: §3 |
| M5 window, steps, decisions | Resolved: §4, §4.8, §6 |

## 5. Readiness

| Step | Could I start? |
|---|---|
| Plan 31, step 0 | Yes, now |
| 1 document, operations | Yes, after part 1 of plan 28 and steps 1 and 5 of plan 29 |
| 2 making the outline | Yes, after step 0 |
| 3 preview, export, drawing | Yes; write in A1 first |
| 4 agent, window | Yes |
| Plan 29 §4.8a | Yes, with the second of its two prerequisites |

**What the other plans still have open, in the way of the prerequisites only:** R2-1, R2-3 and R2-4 of plan 29 must be settled before its step 5. R2-4 (copied processing fields aren't checked against the target clip) is in the same function as `check_steady` and `check_person`; build them together. Neither changes the rules reviewed here. R4-1 and R4-2 of plan 28 concern only part 4, so only the part of §4.8a on faces has to wait for them.

## 6. What was checked, and what wasn't

**Checked in the code:** `Preview::current` and `prepare_upcoming`, `SourcePool`, `VideoSource`, `PictureStore`, `ExactPictures` with `keep_only`, `EffectChain`, `effect.vert` and `effect.frag`, `placement_of`, `scene_at`, `copy_properties`, `replace_clip`, `move_clip`, `run_filters`, the prompt, evaluation case 13, the table of folders in `layers_test.cpp`. In the headers of Vision in the installed SDK: the sentence on earlier masks, the one on sample buffers, the output format.

**Calculated again:** the times of §4.1; the grey values 0.3, 0.5 and 0.7 through limited range with a tolerance of 6; the moved times of a made file from 10 010; 12.5 and 25 percent, and 20 % of the canvas at 3.16 times, in §4.8a.

**Not checked:** speed, sizes and quality of Vision, and whether it takes P010; H.264 of these sizes (also 64 × 64 in the tests) with VideoToolbox; playback with four decoders; how models follow the new prompt; the rest of plans 28 and 29.

## 7. Questions only the user can answer

None for the spec. In step 0 the user chooses the setting, as the spec says.
