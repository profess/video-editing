# Goldfish review of plan 31 (cut out persons; masks on stabilised clips), round 1

| | |
|---|---|
| File | `plans/31-cut-out-persons.md`, working tree |
| `git hash-object` | `e91b1757774f9aed061e999e070c85bd10cd593d` at the start and at the end |
| Date | 2027-01-01 |
| Scope | The whole plan, in two parts: (a) cutting out persons, (b) the rule in §4.3 on masks and stabilising |
| Reviewer | A fresh reader without memory of the design discussion. Nothing was built, no test or model was run. Plans 28 and 29 (neither is built) are taken as the contract and not reviewed. |

## Verdict

| Part | Verdict | Could I start now? | Blocking |
|---|---|---|---|
| (a) Cutting out persons | **Changes needed** | No, as the spec says itself. Only the trial on real footage (S5) can start. | B1 to B4 |
| (b) Masks and stabilising | **Changes needed**, but small | No. One answer by the user and about half a page of text are missing. | B5, B6 |

6 blocking, 9 should fix, 5 minor. The idea holds: a second grey video, and a person as one more shape of a mask. What is missing is mostly the contract with plans 28 and 29. "Text behind a person" can't be done with the operations it names.

**Split the plan.** (b) doesn't depend on (a), is needed earlier, and must not wait for an outline. Either give it a stage of its own with its own row in Plan tracking, or move it into plan 29, which builds stabilising.

## 1. Comprehension

**For the user.** A clip's mask, or the mask of an effect, can have the shape "Person". On the clip it removes the background, so a track below shows through. On an inverted blur it blurs only the background. Text can stand behind somebody: the clip, above it the text, above that a muted copy of the clip that shows only the person. The outline is worked out once in the background with Apple's Vision and stored as a small grey video in the cache of plan 29. Until it is there, a cut-out clip shows its whole picture, a limited effect isn't drawn, and the export waits. All persons in the picture count as one; nobody is recognised.

**For the agent.** It sets the mask with `set_mask`, and has one new tool, `text_behind_person`. "Remove the background" stops being unsupported.

**Stabilising.** It makes a new file in which the picture is shifted, turned and enlarged. Places of masks and faces are measured in the original, so they would lie beside their subject. Therefore a clip has either stabilising or a moving mask. The outline of a person is exempt, because it is made from the stabilised picture. Masks that stand still and clips that follow a face are allowed.

**What I couldn't answer from the documents:** which file the outline belongs to while the stabilised picture isn't ready (B1); what `places` is for a person (B2); how the copy gets onto another track (B3); what happens when nobody is in the picture (B4); whether a mask moved by hand counts before faces are built (B5).

## 2. Blocking findings

### B1. §4.1: the third made file has no identity, and it can be shown with the wrong picture (a)

§4.1 lists the questions but doesn't answer them. The hard one isn't the enum but the pair: an outline fits only the picture file it was made from.

- **Case 1:** a clip is stabilised at 50, picture and outline are ready. The user sets 80. By plan 29 §4.3 the original plays until the new picture is ready. The outline of the 50 version lies beside the person in the original.
- **Case 2:** stabilising fails and the user chooses "Export with the original" (`use_original`, plan 29 §4.4). The outline would have to come from the original. Nobody has asked for that file.
- **Case 3:** the made picture is deleted from the cache and made again. `MadeRequest.original` is a path, and the name contains size and change time. If the made picture is passed as `original`, the outline gets a new name each time, although nothing changed.
- **Times:** if the outline is read from a made picture that starts at 10 010, `run_filters` counts from 0. `starts_at_ms` must stay in the original's time.

**Recommended:**

1. `MadeKind::person`; `MadeFiles` gets `person`. One file per clip, however many of its masks have a person.
2. `recipe_of(clip, person, facts)` is empty unless an enabled effect or the clip's mask has a `person` area. Otherwise it is `"person=1"` after the clip's picture recipe, such as `"deinterlace;stabilise=50;person=1"`.
3. The name is made from the **original** and this recipe, with the maker versions of every step in it. `MadeRequest` gets an optional `from` (the made picture and its `starts_at_ms`), which doesn't go into the name.
4. Same `made_range` as the picture. `starts_at_ms` is that of `from`, or is worked out as in plan 29.
5. The picture is made first, then the outline.
6. **They are used only as a pair:** if the clip has a picture recipe and its made picture isn't in the map, `person` counts as missing too. For a clip in `use_original` the outline is asked for with the recipe without picture steps.
7. The export's check (plan 29 §4.3) covers the third kind.

### B2. §2.2, §4.2: "an area without places" contradicts plan 28 in four places (a)

- **Document:** `MaskArea.places` is a required list of 1 to 2000, and `validate_document` demands at least one (plan 28 §4.1).
- **Operation:** `set_mask` refuses "both or neither of place and `places`" (`params_invalid`). `{shape: person}` is exactly neither.
- **Playback:** `MaskNow` holds areas as numbers, and "count 0" means m = 0. For a person without a file the spec wants something else (the effect isn't drawn, the clip isn't cut). So `MaskNow` must say "has a person" separately from the count.
- **What goes with it:** undefined are `corner_percent` and `rotation_degrees` on a person, `feather_percent` on a mask that is only a person, `searched` together with a person, and the view in `properties_view.cpp`.

**Recommended:** `places` is empty exactly for `person` (the schema's minimum drops to 0, `validate_document` checks it by shape); any place, size, corner or rotation with it is `params_invalid`; `feather_percent` applies only to the other areas; `searched` with a person is refused; `inverted` applies to the whole. `MaskNow` gets `bool person`. The view shows `{"shape": "person"}`. Say that `area_at` is never called for it, and that split, trim, slip, `replace_clip` and `copy_properties` need nothing more.

### B3. §4.2: `text_behind_person` can't be done with `copy_items`, mask and mute (a)

- **`copy_items` copies onto the clip's own track** ("on their own tracks", `src/operations/edits/copy_items.cpp`), at a new time. At the same time it is refused, because the copy overlaps its original. With `make_room` it goes before or after it.
- **The next steps need the copy's id.** A planned edit hands over its whole list of requests before the first one is applied (`PlannedEdit::requests`, `apply_group`), and ids are random (`ids.hpp`). So "mask the copy" and "mute the copy" can't be written down. The id of a new track isn't known either.
- **Not said:**
  - Which track. The text's track may hold other texts, which would go behind the person too, or be the caption track, from which texts can't be moved (D-041).
  - A text that is longer than the clip, or lies over two clips.
  - A clip that already has a mask. Areas of one mask are added together ("the largest counts"), so a cropped clip with a person added isn't "the person within the crop".
  - A clip with opacity under 100, or in a dissolve. `copy_items` drops the transition when the neighbour isn't copied, so the person would be fully visible while the clip below fades in.
  - What happens later: a trim of the clip doesn't trim the copy. Texts and copy drift apart.

**Recommended:** one ordinary operation instead of a planned edit, for example `cut_out_above(clip_id, above_track_id)`: it makes the copy on the next video track above that is free at this time, or on a new one, with the mask `person` and muted, and returns its id. This is a real new operation, so the window can have it too (menu Clip, "Text behind the person"). The tool or menu then only has to bring the text between the two. Rules: exactly one clip under the text, otherwise an error that says so; captions are refused; a clip with a mask of its own is refused; if other texts lie on the text's track in that time, the text goes to a track of its own. Say in the answer that the clip is now there twice and both must be trimmed. Alternatively leave the tool out of the first version and drop CMP-12.

### B4. §4.2: "until ready, the mask cuts nothing" hides the text, and two outcomes have no rule (a, **user**)

- **Not ready:** right after "text behind the person" the upper copy is drawn whole. It covers the text completely, for about 40 s per minute of footage at 30 fps, and longer if other files are made first. The user's text is gone. The rule suits "remove the background", but not this.
- **Failed:** plan 29 offers "Export with the original" after a failure. For a person that means a video without the text, or with the background that should be gone.
- **Nobody in the picture:** the outline is black. "Remove the background" makes the clip invisible, "blur the background" blurs everything. Only the finished file shows this, so neither the agent's answer nor the operation can. Plan 28 has a decision for the same case with faces (the clip gets nothing); here it can't be carried out in the same way.

**Recommended:** the clip's mask cuts nothing while waiting, *except* for the copy of B3: a clip on a track above another clip of the same file and source time isn't drawn until its outline is there. Simpler and also fine: a clip with a person mask is never drawn until it is ready, with "Preparing" on the block. After a failure: no "Export with the original"; the message names the clip and the mask has to be removed. Nobody found (no pixel over 0.5 in any picture): the maker stores this with the file, the block says "No person found", the mask stays.

### B5. §4.3, §6: the rule is needed earlier than it says, and its proposal is open (b, **user**)

The spec says it is needed "as soon as both part 4 of plan 28 and stabilising are built". But moving masks exist from **part 1**: `set_mask` takes `places` with timeline times, and the agent can send them. Part 1 is ready and is the next step of plan 28. With part 1 and stabilising, and without part 4, a mask with three places on a stabilised clip slips and nothing refuses it. The same wrong condition is in plan 29 §5 ("if part 4 of plan 28 is built first") and plan 28 §4.5.

"Stabilising is built" is unclear as well: in plan 29 the field is in step 1, the maker in step 3, and the operation in step 5.

**Fix:** "needed as soon as part 1 of plan 28 and `set_processing` (plan 29, step 5) are both there; whichever comes second builds it. Part 4, if later, adds `blur_faces`." Put the same sentence into plans 28 and 29. And the user has to confirm proposal 1.

### B6. §4.3: the refusal isn't specified (b)

Missing is what an operation needs: the code, the message, the field, and what happens with many clips.

- **No rule code.** Codes are a contract with the agent (`src/operations/AGENTS.md`).
- **Many clips.** `set_processing` takes up to 500. Is one clip with a moving mask enough to refuse all? Operations today are all or nothing.
- **`blur_faces` isn't mentioned, but it is the main case.** It plans one group over a whole track, and `apply_group` is all or nothing. One stabilised clip out of 40 would leave all 40 faces visible, or the tool fails with the error of an operation the model never called.
- **`copy_properties`:** "too" isn't enough. `look` carries stabilising (plan 29 §4.8), `effects` and `place` carry masks (plan 28). Copying `look` and `effects` together can remove one and bring the other. So the *result* counts, not each part.
- **Effects that are switched off:** does their moving mask count? If not, `set_effects` with `enabled: true` makes the forbidden pair, and that operation has no such check.

**Recommended:**

1. `bool moves(const Mask&)` in `masks.*`: an area with more than one place, or `searched`. A `person` area doesn't count; say so.
2. One shared check `check_steady(op, clip, field)` in `src/operations/support/`, run on the changed clip in `set_processing`, `set_mask` and `copy_properties`. Switched-off effects count. It looks only at the result, so the order of the parts doesn't matter.
3. Rule `mask_moves_when_stabilised`. Two messages: "clip c1 has a mask that moves (blurred faces): remove it with blur_faces remove before stabilising" and "clip c1 is stabilised: set stabilise_percent to 0 first". The whole operation is refused and names all clips concerned.
4. `blur_faces`: stabilised clips get nothing, all others are done, and the answer lists them as "faces can still be seen". This is how the plan treats clips with 8 effects.
5. Not in `validate_document`: its error ends the agent's run (plan 28 §4.1 says so).
6. Window: the slider "Stabilise" is disabled with the reason if a selected clip has a moving mask; "Blur faces" shows the same note as the tool.

`split`, `trim`, `copy_items`, `replace_clip` and `join_clips` (only joins clips whose properties are equal) can't create the pair. A sentence on this saves the next reader the search.

## 3. Should fix

### S1. §4.3: following a face shifts by much more than "a little" (b, **user**)

By plan 29 §4.6 the picture is enlarged by z = 1 + 0.25·a, and it may shift by up to (z − 1)/2 of the file's width to each side. `follow_face` in plan 28's own example (16:9 in 9:16, drawn 3412.8 wide on 1080) makes this 3.16 times as large on the canvas:

| Strength | Largest shift, of the file | Of the canvas | Enlarging alone, face at 0.7 |
|---|---|---|---|
| 50 | 6.25 % | 20 % | 8 % |
| 100 | 12.5 % | 40 % | 16 % |

These are the limits and not typical values, but the enlargement alone applies always. In vertical video, where following is used, the face can leave the picture. Refusing isn't possible, as the spec says rightly. **Recommended:** correct the sentence; `follow_face` on a stabilised clip adds a note ("the face may stand beside its place; check"), and so does the agent's prompt for the other order. Optionally `follow_face` includes z, which removes the constant part.

### S2. §4.3: masks that stand still also lie beside their subject (b)

"They belong to the frame, not to something in the picture" is true for a crop. But plan 28 tells the agent to look with `view_frames` and to put an estimated area on "a part of the picture", and its §2 says areas "stay on their subject".

A number plate covered at x 850 to 950 (thousandths): stabilised at 50 it lies at 894 to 1006. Half of it can be seen, before any shift by the camera path. **Recommended:** keep it allowed, but the answers of `set_processing` and `set_mask` get a note when an *effect* has such an area and the clip is stabilised, and one sentence goes into the prompt. `view_frames` shows the original, so the agent can't see the mistake; say that too.

### S3. §4.2: the second decoder has consequences in both places that open files (a)

- **Export:** `ExactPictures::keep_only(clips)` closes every decoder whose key isn't a clip id on the screen. A key `c1:person` would be closed after each frame and opened again: a seek and a decode from the last key frame for every picture.
- **Preview:** the key must be in `in_use`, or `SourcePool::trim` may close it; `prepare_upcoming` must open it ahead, or every cut onto such a clip begins without an outline.
- **Both pictures must be of the same time.** They are decoded on threads of their own, and `picture_at` gives the *nearest* picture at hand. Without a rule the outline runs behind a walking person. Recommended: `frame.exact` needs both; if the outline of this time isn't decoded yet, take the nearest; if there is none, `frame.complete = false`, so that the last frame stays. "File is missing" and "not decoded yet" are two different cases.
- **Which time is asked for:** the same as for the picture, also with `smooth_motion` (plan 29 §4.3).
- **Three decoders, not two.** In "text behind a person" the clip and its copy have different ids, so the file is decoded twice and the outline once. At 4K that is two full 4K decoders. The risk table and the manual test speak of two decoders and a small grey file. Measure this case, or let both clips share a decoder.

### S4. §4.2: "samples it at the place in the file's picture" needs a formula (a)

By plan 28 masks are applied in `effect.frag`, in target pixels. That shader knows the drawn picture (`inside()`), not the part of the file it shows; `left`, `top`, `across`, `down` are only in `video.vert`. **Write:** `p = vec2(left, top) + inside() * vec2(across, down)` in the upright picture, with those four as a new value in the block. This also handles flips (negative `across`) and `cover`. The made outline is upright, so the original's `rotation` must not be applied to it.

Also say: a third texture binding, with something bound when there is no person; only the luma plane is read, and its limited range (16 to 235) is stretched to 0 to 1 before `ss(0.3, 0.7, …)`, or the file is marked full range. Otherwise the thresholds shift to about 0.28 and 0.74.

### S5. §4.2, §5: Vision, cuts, vertical video, and the quality gate (a)

- **Cuts inside a clip.** "One request object for all pictures": Apple's header says it "may hold on to previous masks to improve temporal stability". After a cut the old outline can remain for a few pictures. Start a new request at each cut, found with `scdet` as in plan 29 §4.6.
- **Input.** `VNGeneratePersonSegmentationRequest` is a `VNStatefulRequest`. Its header says such requests need `CMSampleBuffer`s with times, or `VNErrorTimeStampNotFound` is returned. Say what the trial of 2026-12-30 used. Plan 29 delivers `CVPixelBuffer`s.
- **Vertical video.** 512 × 384 "stretched" leaves 384 lines for 1920 if the picture is 1080 × 1920, where persons are mostly filmed standing. Check what Vision returns for a vertical picture, and keep its shape instead of a fixed one.
- **The gate has no bar.** "Look at real footage before building the rest" should be step 0, with clips, criteria and the alternative: `accurate` makes the outline with "matting refinement" by Apple's header. At 66 ms, a minute of 30 fps takes 2 minutes. The result decides the file's size, the disk space and B4's waiting time, so it comes before the format is fixed.

### S6. Photos aren't mentioned (a, **user**)

Photos can be placed on video tracks in today's code (`is_still`). "Remove the background of this photo" is an obvious wish. Plan 29 makes nothing for stills, and they use `StillStore`, not decoders. With the spec as it is, a person mask on a photo waits for ever and blocks the export. **Recommended:** refuse it in the first version (`property_not_applicable`, also in `copy_properties`; `replace_clip` with a photo removes the person area), and write it under "Not included".

### S7. §4.2: person and crop can't be combined (a)

"It can stand with others (the largest counts)" adds the areas. What people want is mostly the opposite: only the person in the left half, or without the passer-by on the right. Say that this isn't possible, and let the agent say it. Allow `person` only as the single area of a mask in the first version; this also removes half of the questions in B2. If combining is wanted, it should be an intersection, decided now, because the meaning of stored projects can't change later.

### S8. Agent: what it has to know and where the effect goes (a)

- **The blur of the background belongs at the beginning of the effects.** `set_effects` with `add` puts it at the end. After `mirror`, `wave` or `zoom_blur` the person is no longer where the outline is. Plan 28 §4.4 solved the same for faces by putting the blur first.
- **The text for the prompt is missing:** which request leads to which call; look with `view_frames` whether there is a person; "it takes a while"; all persons count; what is under a removed background (black, if no track is below).
- **Evaluation case "Remove the background":** the projects are made up, without media, so the agent can't see a person. Give the expected result: a clip mask with `person` on all clips, or also no edit with a question? Name cases for "blur the background" and "put the title behind the person".
- **Texts that tests demand:** `activity_of` in `progress.cpp` for a new tool, `describe.cpp` for a new operation, the tests that count tools and operations.

### S9. §4.4: tests are too few to catch the mistakes above (a and b)

Add for (a): picture and outline of different versions are never shown together (B1, the three cases); flip, `cover`, a turned phone video and a vertical one with a grey picture that has a bright corner; numbered pictures, where each outline belongs to the picture shown, in preview and export; an export opens the outline once and not once per frame; `inverted`; grey values 0.3, 0.5 and 0.7 through a real encoded file; a cut inside a clip; nobody in the picture; an effect with a person that is switched off needs no file; a photo; each rule of B2 and B3.

Add for (b): a mask with two places, and one with `searched`, each in both orders; a single place is allowed; a person is allowed; a switched-off effect; `copy_properties` with `look` alone, `effects` alone and both; 0 removes stabilising; 40 clips in `set_processing` and `blur_faces`, of which one is concerned; after `remove` it works.

## 4. Minor

- **M1. Plan tracking, §4.1:** "step 1 of plan 29 be built" isn't enough by §4.1's own fourth point: "Preparing" is in step 5. Recommended: blocked by steps 1 and 5, or step 5's progress bar moves to step 1. What is open in the other plans isn't in the way of (a): R2-1, R2-3 and R2-4 of plan 29 concern `smooth_motion` and copied fields, R4-1 and R4-2 of plan 28 concern faces. Only the copying of `look` (R2-4) touches (b).
- **M2. §4.2, §4.4:** "The export waits" and "the export refuses while the file isn't ready" both hold (the controller waits, `export_video` fails). Name them, or they read as a contradiction.
- **M3. §4.2:** the time holds (21 ms × 1800 = 38 s), but without decoding and for 30 fps. At 60 fps it is 76 s, and with smooth slow motion there are 2 or 4 times as many pictures. The first row of §3 argues only with 60 fps.
- **M4. §3:** an alternative is missing: `VNGeneratePersonInstanceMaskRequest` (macOS 14) separates people from each other. It loses because the app runs from macOS 13, but it would answer "only the man on the left". Name it for later.
- **M5. §4.2, §4.5:** plan 28's block "Crop" has none, rectangle, ellipse and square, so "Person" isn't the third choice there. Say which controls disappear for it, and that the preview draws no line. The list of decisions lacks the rule of §4.3. The spec has no steps; suggested: 0 trial, 1 document and operation, 2 maker, 3 drawing and export, 4 agent and window.

## 5. Questions only the user can answer

1. **(b)** Are stabilising and moving masks on one clip refused in the first version (§6, 1)? Recommended: yes.
2. **(b)** `blur_faces` on many clips of which some are stabilised: do the others and name the rest (recommended), or refuse everything?
3. **(b)** Following a face on a stabilised clip can be off by up to 20 % of the canvas at strength 50. Is a note enough (recommended)?
4. **(a)** While the outline is being made: is the whole clip shown, or nothing of it (recommended, because otherwise the text behind the person disappears)?
5. **(a)** Nobody in the picture: keep the mask and say so on the clip (recommended), or ignore it?
6. **(a)** Is "text behind a person" part of the first version, although the clip is then there twice and both must be trimmed together?
7. **(a)** Photos: leave them out for now (recommended)?

## 6. What holds, and what wasn't checked

**Checked in the code:** `copy_items`, `copy_properties`, `join_clips`, `move_clip`, `apply_group`, planned edits, `Preview`, `SourcePool`, `ExactPictures`, `EffectChain`, the two shaders, the evaluation case "Remove the background" (it is number 13) and the sentence in `system_v4.md`. Shaking is no problem for a copy: it depends on the file and its time, not on the clip. The header files of Vision in the installed SDK were read for S5 and M4.

**Not checked:** speed and quality of Vision, what size it returns for a vertical picture, whether it really needs times, how much of an old outline stays after a cut, H.264 of this size with VideoToolbox, and playback with three decoders. The shifts in S1 and S2 are calculated from plan 29's formulas.
