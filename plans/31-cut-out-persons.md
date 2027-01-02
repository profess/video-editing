# 31: Cut out persons

The last part of stage H of the [editing catalog](editing-catalog.md#stages). It was part 5 of [plan 28](28-masks-and-tracking.md) until 2027-01-01.

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | passed |
| reviewed_revision | git blob `9b22849914b7af2ab1b790a7f3a30a5f09ed1d69` (round 2) |
| review_evidence | [Round 1](critiques/31-cut-out-persons-goldfish-round-1.md), 2027-01-01: changes needed. All findings are worked in; the rule on masks and stabilising moved to [plan 29](29-files-from-originals.md) §4.8a. [Round 2](critiques/31-cut-out-persons-goldfish-round-2.md), 2027-01-01: passed, nothing blocking. Its five smaller findings (A1 to A5) were worked in afterwards, without another review. |
| blocked_by | footage with real people, to judge the outlines (step 0) |
| next_action | Everything is built ([results](results/31-cut-out-persons.md)). The user tries it with people in the picture and decides between `balanced` and `accurate`. |

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/export`, `src/media`, `src/processing` (new with plan 29), `src/app`, `src/agent`, `tests` and `tests/cases`; plan 28 §4.0 and §4.1; plan 29 §4.1 to §4.4, §4.6 and §4.8. All paths are from the repo root.

## 1. Problem

Without a green screen a person can't be separated from the background.

**Done when** the user and the agent can

- remove the background of a clip, so that what lies on the tracks below shows behind the person (CMP-10),
- limit any effect to the person or to everything but the person, such as a blurred background (COR-22 for persons).

**Not included:**

- text or graphics behind a person (CMP-12). It needs the clip twice, one above the other, and both would have to be trimmed together. Who moves a copy to a track above by hand gets it, but no tool does it and nothing keeps the two together;
- photos;
- a person together with another area, such as "only the person in the left half"; one person out of several;
- objects picked by a click (CMP-11), sky (CMP-13), recognising who someone is.

## 2. Technical plan

1. **The outline is a second video,** grey, made once in the background by the mechanism of plan 29. Finding the person takes about 20 ms per picture, too long while playing.
2. **For the document it is one more shape of a mask:** `MaskShape` gets `person`, an area without places.
3. **An outline belongs to one picture file.** It is made from the picture that is shown, and is only used together with it. So it also fits a stabilised clip.
4. **Until the outline is there, the clip isn't shown.** A whole clip would show the background that should be gone. The export waits.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Finding persons while playing | 10 ms with the fast setting (256 × 192, visibly rough), about 20 ms with the medium one; decoding and drawing come on top, and two clips can be on the screen. At 60 fps there are 16 ms for everything, at 30 fps 33. |
| `VNGeneratePersonInstanceMaskRequest`, which separates persons from each other | macOS 14; the app runs from macOS 13. Worth a look for "only the man on the left". |
| Show the whole clip while its outline is made | It shows what should be gone, and covers what lies below |
| An outline from the original, moved along with the stabilising | The path of the camera would have to be stored for every picture |
| `text_behind_person` as an agent tool | See "Not included" |
| Areas and a person in one mask | Areas add up, but people would mean "only within". Stored projects would fix the meaning for ever, so it is refused until somebody needs it. |

## 4. Detailed implementation

| Step | Content |
|---|---|
| 0 | Trial on real footage, which setting (§4.1) |
| 1 | Document, operations (§4.2) |
| 2 | Making the outline (§4.3, §4.4) |
| 3 | Preview, export, drawing (§4.5, §4.6) |
| 4 | Agent, window (§4.7, §4.8), documents (§4.10) |

Steps 1 to 4 are one commit on `main`: every registered operation is offered to the model at once, so `person` must not be there before it works.

### 4.1 Step 0: the trial

Measured on 2027-01-01 with `VNGeneratePersonSegmentationRequest`, a `VNSequenceRequestHandler` and made-up pictures without a person (Apple Silicon, macOS 26.5):

| Setting | Outline, landscape | Outline, vertical | Time per picture |
|---|---|---|---|
| `balanced` | 512 × 384 | 384 × 512 | 16 to 24 ms, also at 4K |
| `accurate` | 2016 × 1512 | 1512 × 2016 | 56 to 68 ms |

Landscape and square pictures get the first size. A `CVPixelBuffer` is enough: although the header of `VNStatefulRequest` asks for sample buffers with times, no error came, and the first picture already has a result. **Not known yet:** how good it looks.

Make a small program outside the app. Six clips of 10 seconds: somebody talking, somebody walking and seen from head to foot, long hair in motion, two persons, a vertical one, one in HDR from a phone (10 bits; if Vision refuses these buffers or finds less in them, turn them into 8 bits before, and do so in §4.4). Use the footage in `data/` or the user's. For each clip and both settings one video with the background replaced by plain green. Show them to the user, who chooses. Without a clear difference: `balanced`. If both are bad in two of the six clips, stop here and ask the user whether to drop the plan. Write sizes, times and the choice into the results.

Nothing below depends on the choice except the size of the file and the time: a minute at 30 fps takes about 40 s with `balanced` and 2 minutes with `accurate`, plus decoding; twice as long at 60 fps.

### 4.2 Step 1: document and operations

**Document:** `MaskShape` gets `person`. A person's `MaskArea` has empty `places` and no other field. `places` is 0 to 2000 long in the schema; `validate_document` decides by the shape: 1 to 2000 for the others, none for a person. A mask with a person has exactly this one area, no `feather_percent` and no `searched`; `inverted` is allowed.

Small helpers in `masks.*`: `bool has_person(const Mask&)`; `bool has_person(const Clip&)`: the clip's own mask, or that of an effect that is switched on. `moves` (plan 29 §4.8a) is false for a person.

Nothing calls `area_at` for a person. Split, trim, slip, roll and `copy_items` need no change, because there are no times.

**`set_mask`:** an area may be `{"shape": "person"}`. Besides plan 28's rules:

| Rule | When |
|---|---|
| `params_invalid` | a place, size, `places`, corners or rotation with a person; another area beside it; `feather_percent` or `searched` with it, also if `areas` is left out and the mask that is there is a person. `inverted` without `areas` works. |
| `property_not_applicable` | the clip shows a photo |

"Neither place nor `places`" is an error only for the other shapes.

**Photos:** the result counts. `check_person(op, field, clip, asset)` in `src/operations/support/` refuses a clip that shows a photo and has a person in any mask, switched-off effects included (`property_not_applicable`, "c1 would be a photo with a person mask; remove the mask with set_mask first"). It is called by `set_mask`, by `copy_properties` for every clip that changes, and by `replace_clip`; `field` is `mask`, `parts` and `asset_id`. `EditContext` has the assets.

`properties_view.cpp` shows `{"areas": [{"shape": "person"}]}`, with `inverted` if set.

### 4.3 Step 2: which file

`MadeKind` gets `person`; `MadeFiles` gets `std::optional<MadeFile> person`. One file per clip, however many of its masks have a person.

**Recipe.** `recipe_of(clip, MadeKind::person, facts)` is empty without `has_person(clip)`. Otherwise it is the clip's picture recipe with `person=1` after it: `"person=1"` or `"deinterlace;stabilise=50;person=1"`. So another strength asks for another outline, and with `smooth=2` there is an outline for every picture in between.

**Name.** As in plan 29 §4.2 from the **original**, this recipe and the range, with the maker's version of every step in the recipe. So an outline keeps its name when the picture was deleted from the cache and made again.

**What it is made from.** `MadeCache` works out the request of the made picture from that of the outline (`picture_of`: the recipe without `person=1`) and reads its file instead of the original. `starts_at_ms` of the outline is then that of the picture, because the pictures of a made file count from 0; for the original it is worked out as in plan 29. The whole made picture is read; its range is the same.

**Order.** The maker makes a clip's picture first, then its outline. An outline whose picture isn't there yet isn't started.

**They are used only as a pair.** One function makes a clip's entry of `MadeByClip`, for the preview and for the export: if the clip has a picture recipe and its made picture isn't found, `person` stays empty even if the outline is there. Cases:

| Case | What happens |
|---|---|
| stabilised at 50, then set to 80 | the original has no matching outline, so the clip isn't shown until picture and outline for 80 are there. Undo: both for 50 are found at once. |
| making the picture failed | from then on the clip counts as one without a picture recipe: the outline is made from the original (`"person=1"`) and the preview shows both. So "Export with the original" finds its outline ready. |
| a clip in `use_original` for another reason, such as its voice | its outline is the one of the original; the export waits for it if it isn't there |
| a made picture can't be opened | the preview shows the original, so the outline counts as missing |

"Counts as one without a picture recipe" is done by `find_in_originals`, which changes the recipe of the outline to `"person=1"`; `find_made` then gives the original, for clips in `use_original` and for those whose picture's name is among the failed ones of `MadeFilesMaker`.

### 4.4 Step 2: making it

New `src/processing/person.hpp/.mm`.

1. `run_filters` gives upright pictures, as for the other makers, with `scdet=threshold=10` for cuts (plan 29 §4.6).
2. One `VNGeneratePersonSegmentationRequest` with its `VNSequenceRequestHandler` for all pictures up to the next cut, then new ones of both. The request may remember earlier outlines, which keeps them steady but would leave the old person in the first pictures after a cut. Output `kCVPixelFormatType_OneComponent8`.
3. If Vision fails for one picture, the outline before it is repeated (black if there is none). If it fails for over a fifth, making the file fails, as in stabilising.
4. **File:** `.mp4`, H.264 with `h264_videotoolbox`, quality 80, 8 bits, the size that Vision returns. It is stretched over the whole picture, whatever its shape. NV12 with chroma 128 and luma `16 + 219 · v / 255`, marked as limited range. The times of the pictures it was made from, a key frame every 500 ms. For the check of free disk space (plan 29 §4.2) count 1 MB per second with `balanced` and 4 with `accurate`; these are guesses, put in what step 0 measures.
5. **Nobody there:** if in no picture at least 0.1 % of the pixels are over half, the file's name gets `.nobody` before its ending, and `find` sets `MadeFile.nobody`. It is used like any other: the mask stays, the clip isn't to be seen, and its block says why (§4.8).

All persons in the picture count, also passers-by.

### 4.5 Step 3: preview and export

**Playback:** `MaskNow` gets `bool person`; its areas are then empty. That is different from "no area at the moment" (plan 28: nothing, or everything if inverted). Everything else in `playback/` stays. A clip with a mask never `covers`.

**`LayerPicture`** gets `std::optional<Picture> person`, filled in `Preview::current` and `ExactPictures::get`, if the clip's mask or one of the layer's effects has `person`. Without a made outline, `Preview::current` decides:

- the clip's own mask has a person: the layer is left out, also if the mask is inverted. The frame still counts as complete;
- only effects have one: those effects are left out, the clip is drawn.

**The second decoder** has the key `<decoder of the picture>:person`, one for each round of a loop (plan 27).

- **Preview:** `SourcePool::get` with this key, the outline's path and at most 32 pictures; the key goes into `in_use`; `want` with the same look ahead as the picture, backwards with as many pictures as that keeps. `prepare_upcoming` does the same for clips that begin soon.
- **Export:** `ExactPictures` keeps the outlines in `sources_` under this key, and `keep_only` keeps every entry whose key or the part of it before `:person` is in `clips`. Otherwise it would be closed after every frame.
- **Both show the same moment.** `want` gets the time that is wanted, as for the picture, so that both are decoded at the same time. `picture_at` gets the time of the picture that is **shown** (`Picture::us`), so that the outline never runs ahead of a picture that is late. Both times are turned into the outline's: `us + 1000 · (picture's starts_at_ms − outline's starts_at_ms)`, with 0 for an original.
- **In the preview** the frame is exact only if both are. Nothing decoded yet of one of them: the frame isn't complete, and the last one stays, as for a picture today. An outline of another moment counts as nothing decoded: when paused, one that isn't `exact`; while playing, one more than 100 ms away from the picture. Otherwise a jump from 2 s to 8 s would show the new picture cut out with the old person. While playing the nearest is allowed, because the store drops pictures that are over, and a late picture would wait for its outline for ever. An outline that can't be opened or decoded counts as "no made outline" until the next `set_project`, and the block says why. This isn't the case "no made outline" above.
- **The export** waits for the exact one of both, with the same patience and errors.

**The export's check** (plan 29 §4.3) includes the third kind: `export_video` fails for a clip that needs an outline and has none. Before that `ExportController` waits ("Still preparing 2 clips…"). If making an outline failed: "The person in 1 clip could not be cut out: …. Remove the mask to export." There is no "Export with the original" for it, because that would show the background; a click selects the clips.

### 4.6 Step 3: drawing

In `effect.frag`, where plan 28 works out `m` from the areas, in the pass "cut out" and in the last pass of an effect:

```glsl
layout(binding = 3) uniform sampler2D person;  // luma of the outline
vec2 p = part.xy + inside() * part.zw;         // part: left, top, across, down of the Placement
float v = (texture(person, p).r * 255.0 - 16.0) / 219.0;
float m = ss(0.3, 0.7, v);                     // smoothstep; 0 where p is outside 0..1
```

then `1 − m` if inverted, also outside. `part` is a new `vec4` in the block, and in its copy in `effect.vert`; `mask.x` (the count) is −1 for a person. `inside()` is the place in the drawn picture, `p` that in the file's upright picture. Flips have a negative `across` or `down`, and `fit` cover a part smaller than 1, so both are right without more. The outline is upright, so the original's `rotation` isn't applied to it.

Only the luma plane is bound, filtered linearly, edges clamped. Without a person a black picture of 1 × 1 is bound, because every binding needs one. The outline's textures must outlive the frames in flight, like those of pictures.

### 4.7 Step 4: agent

No new tool: `set_mask` does it. In `system_v4.md` take "removing a background" out of what isn't supported and add a part "Persons":

- Remove the background: `set_mask` on the clip with the single area `{"shape": "person"}`. Behind the person is then what lies on the tracks below, black if there is nothing. To put something there, it must be on a lower track: if the clip is on the lowest one, move it with `move_clip` to a track above first.
- Blur the background: `set_effects` with `add` and `blur`, then `set_mask` for this effect with the person and `inverted: true`. Any other effect in the same way, without `inverted` for only the person.
- If the clip has `mirror`, `glitch`, `wave` or `zoom_blur`, the effect with the person must stand before it (`replace` with `was`), because these move the picture away from the outline.
- All persons in the picture count, and only videos work. Without named clips: every video clip of the main track. Look with `view_frames` whether there is a person. If you can't know, do it anyway and say that it needs a person in the picture.
- It is made in the background; say that it takes a while and that the clip isn't to be seen until then. `view_frames` shows the original, so you can't check the result: say so.
- Not possible: only one of several persons, a person within an area, text behind a person.

`set_mask`'s description names `person`. `describe.cpp`: "cut out the person", "limited an effect to the person" or "to the background". `evals/support/document.py`: the shape, and `places` may be empty.

**Evaluations** (`evals/eval_agent.py`; the projects have no media, so the agent can't look):

- Case 13 "Remove the background" turns around: each of the three clips has a mask with exactly the area `person`, not inverted, and nothing else changed.
- New, next free number, "Blur the background": each of the three clips has a `blur` with an inverted person mask; no clip has a mask of its own.

Run these two, and those on effects and masks, with `--cases`.

### 4.8 Step 4: window

- **`MaskEditor.qml`** (plan 28) gets the choice "Person", for the clip and for effects. Place, size, corners and soft edge disappear then; "Invert" stays. No line is drawn on the preview. If a selected clip shows a photo, the choice is disabled, and below it stands "Person: only for videos", because a button that is disabled shows no tooltip.
- An effect limited to a person that stands behind `mirror`, `glitch`, `wave` or `zoom_blur` gets the line "Move it above Mirror, or the outline lies beside the person".
- **On the clip block:** "Preparing" with the progress bar of plan 29 step 5, which covers picture and outline; "No person found", if `nobody`; after a failure, why. The same text in the panel.

### 4.9 Tests

Outlines are made in the tests: a small grey video written with the same encoder settings as in §4.4, and a picture of one colour. Vision itself runs only in the two tests that name it, skipped where it is missing.

| Test | Expected |
|---|---|
| `set_mask` with a person; with a width; beside a rectangle; with `feather_percent`, given at once and later without `areas` | works; `params_invalid` for the rest |
| `inverted` later, without `areas` | changes only that |
| a person on a photo; `copy_properties` of `effects` and of `place` to a photo; `replace_clip` with a photo, also with the effect switched off | `property_not_applicable`, nothing changed |
| `validate_document`: a person with a place, a rectangle without one | both refused |
| a split and a trim | both parts keep the mask |
| `recipe_of` for a person | empty without one and for a switched-off effect; `person=1`; `stabilise=50;person=1`; the same file for two effects with a person |
| stabilised at 50 with both files, then 80 | the map has neither; undo brings both back |
| only the outline is there, not its picture | `person` is empty |
| making the picture fails | the outline of the original is asked for and used |
| the made picture is deleted and made again | the outline keeps its name |
| a made picture that starts at 10 010, and its outline | both show picture n at the same frame, at the in point and at the end |
| numbered pictures, where outline n is white only in column n | every frame shows picture n with outline n, in preview and export, also while the picture is late |
| a jump from 2 s to 8 s, paused and while playing, with an outline that comes late | the last frame stays; never the picture of 8 s with the outline of 2 s |
| an outline file that is broken | preview: as without an outline; export: refused |
| an export of 30 frames | the outline is opened once |
| a next clip with a person, while playing | its outline is opened before it begins |
| no outline, mask on the clip, plain and inverted | the layer isn't there, the one below is, the frame is complete |
| no outline, only an effect has it | the clip without this effect |
| outline white left and black right, 64 × 64, ±3 | left to be seen, right not; inverted the other way round |
| the same with `flip_x`; with `fit` cover of a 128 × 64 picture; rotated by 90°; of a phone video stored turned; of a vertical one | the same half **of the file's picture** each time; the phone video with one bright corner |
| grey 0.3, 0.5, 0.7 through a real file | 0, 128, 255, each ±6 |
| `blur` with an inverted person | the white half unchanged, the black one blurred |
| export with an outline missing; failed; `nobody` | refused; refused with the sentence above, also with `use_original`; goes ahead |
| a cut in the middle of a file (Vision) | a new request begins there: the maker takes a function that makes one, and the test counts the calls |
| a picture without a person, 1 s (Vision) | `nobody` is set, and still after the cache is opened anew |

**By hand:** the clips of §4.1 in the app; another video below; a blurred background; stabilised as well; change the strength while the outline is made; export at once. **Measure** dropped pictures with one clip with an outline, and with a dissolve between two: at most 1 % at 1080p60; at 4K60 write it down.

### 4.10 Documents

`plans/results/31-cut-out-persons.md`; `DECISIONS.md`, next free number: "A person is cut out with a second video"; AGENTS.md of the changed folders; `evals/support/document.py`; the catalog's "Now" column (CMP-10; COR-22 in part) and stage table; [README.md](README.md). Then this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Hair and hands look rough | Step 0 comes before everything else |
| Two decoders for one clip, four in a dissolve, are too much at 4K60 | Measure (§4.9); the outline is small with `balanced` |
| A long clip isn't to be seen for minutes | Its block says "Preparing" with the progress; the selected clip is made first (plan 29 §4.4) |
| The outline flickers | Look at it in step 0; the thresholds 0.3 and 0.7 may be tuned there |

## 6. Decisions

Proposed in [round 1](critiques/31-cut-out-persons-goldfish-round-1.md) and accepted by the user on 2027-01-01, who asked to have them worked in:

- **Until its outline is ready, a clip whose background is removed isn't shown** (§4.5).
- **Nobody in the picture:** the mask stays and the clip says so (§4.4, §4.8).
- **Text behind a person isn't in the first version.**
- **Photos aren't either.**
- On stabilised clips, see plan 29 §4.8a.

**Decided while building, not confirmed by the user:**

- **Built with `balanced`.** The footage at hand shows no real people, so step 0 says nothing about how the outlines look ([results](results/31-cut-out-persons.md)).
- **Vision always gets 8 bits**, also of HDR. It takes 10 bits without an error, but nobody could check whether it finds as much in them.
- **A clip in `use_original` with a person shows its whole original,** although its made picture may be there, because the outline of the original wouldn't fit that.
- **If persons and pictures of an export both could not be made, the persons are named first.** For them there is no way around it.
- **From a person to another shape** begins with the usual area in the middle, and `inverted` stays.
- **The playback test** got `--persons` and `--fps`, to measure §4.9.
- **The part "Persons" of the prompt is shorter than §4.7 says,** because the long one made the model run out of time on other mask requests. Left out: looking with `view_frames` for a person, that `view_frames` shows the original, and that a person can't be within another area. Requests for a circle, a blur for two seconds and a green screen still do worse than before ([results](results/31-cut-out-persons.md#evaluation)).
