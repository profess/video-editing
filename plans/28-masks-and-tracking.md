# 28: Masks, moving effects, green screen and faces

Stage H of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | master |
| status | implementing |
| goldfish | changes-needed |
| reviewed_revision | git blob `ddd905e9890a3e7e25975c218d9e9d18875fcca1` (round 4: parts 1 and 4; before tracking update); parts 2 and 3 retain round 3 evidence |
| review_evidence | [Round 1](critiques/28-masks-and-tracking-goldfish-round-1.md), 2027-01-01: part 3 passed, the others need changes. All findings are worked in; part 5 moved to [plan 31](31-cut-out-persons.md). [Round 2](critiques/28-masks-and-tracking-goldfish-round-2.md), 2027-01-01: part 3 passed, parts 1, 2 and 4 need changes. All findings are worked in. [Round 3](critiques/28-masks-and-tracking-goldfish-round-3.md), 2027-01-01: parts 2 and 3 passed, parts 1 and 4 need changes. All findings are worked in. [Round 4](critiques/28-masks-and-tracking-goldfish-round-4.md), 2027-01-01: part 1 passed; part 4 had three findings. R4-3 is decided by the user and worked in; R4-1 and R4-2 were settled with its recommendations while building part 4 (§6), without another review. |
| blocked_by | none |
| next_action | Parts 1 to 4 are built: [results](results/28-masks-and-tracking.md). By hand: part 3 on a real green-screen recording; part 4 on a real interview, two people walking past each other and a crowd |

| Part | Content | Needs | Status | Goldfish |
|---|---|---|---|---|
| 1 | Masks: crop, round corners, circle, effects on a part of the picture | plan 21 (built) | built ([results](results/28-masks-and-tracking.md)) | passed (round 4) |
| 2 | Effects and looks that change over time | plan 21 (built) | built ([results](results/28-masks-and-tracking.md)) | passed (round 3) |
| 3 | Green screen | plan 21 (built) | built ([results](results/28-masks-and-tracking.md)); not tried on a real recording | passed (round 3) |
| 4 | Faces: find, blur, follow | part 1; the sentence on vertical video also [plan 26](26-export-options.md) | built ([results](results/28-masks-and-tracking.md)); not tried on real footage of people | changes-needed (round 4); R4-1 and R4-2 settled while building |

Each part is reviewed, built and committed on its own, in this order or another that respects "Needs".

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/footage`, `src/analysis`, `src/agent`, `src/app`, `tests` and `tests/cases`; [plan 21](completed/21-effect-list.md) §4 and its results. All paths are from the repo root.

## 1. Problem

An effect always covers a clip's whole picture for its whole length. "Blur the face", "only the left half", "the blur gets stronger", "take out the green" and "make it vertical and follow the speaker" aren't possible.

**Done when**

- a clip can be cropped to a rectangle with round corners or an ellipse, with a soft edge (FRM-10, 11; CMP-5 soft edge, 6 rectangle and ellipse, 7), and an effect can be limited to such an area or to everything but it (COR-21; FX-27; GFX-8 without magnifier);
- the strength of an effect, the rotation and the look can have keyframes (KEY-2 for these), with two more curves (KEY-4 in part);
- green, blue and dark or bright backgrounds can be made transparent (CMP-3, 4 without difference key);
- faces are found, can be blurred while they move (TRK-5 faces, 7, 8 faces) and followed (TRK-9, FRM-22).

**Not included:** cutting out a person ([plan 31](31-cut-out-persons.md)), drawn masks and polygons, rotoscoping (CMP-8), one track cutting out another (CMP-9), objects picked by a click (CMP-11), sky (CMP-13), number plates, tracking of any point or surface (TRK-1 to 4), text or stickers that follow something (TRK-6), correcting one colour (COR-20), keyframes for effect settings other than the amount, a curve editor (KEY-5), copying keyframes (KEY-6), motion paths (KEY-9, FRM-21), captions that avoid faces (CAP-2).

## 2. Technical plan

1. **One `Mask` for both uses:** on the clip it cuts the picture; on an effect it says where the effect works. A mask has 1 to 8 areas, so several faces are one mask.
2. **Mask areas are measured in the file's picture,** not on the canvas. So they stay on their subject when the clip is moved, scaled or fitted differently.
3. **An area can move:** a list of places at source times. Tracking only fills in this list. The mask knows nothing about faces.
4. **The green screen is one more effect** in the table of plan 21.
5. **Faces are a layer of the footage index,** made once with Apple's Vision. The agent's tools turn it into ordinary operations: masks and keyframes.
6. **What belongs to an effect stays with it.** `set_effects` never changes masks or keyframes of an effect that stays; only `set_mask` and `set_keyframes` do.
7. **Once a clip has blurred faces, everything outside the searched part of its file is blurred whole.** Too much blur is better than a face nobody noticed. A clip without a face gets nothing at all.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Crop as four fields on the clip | A second mechanism next to masks, without round corners and soft edges |
| A mask as an effect in the list | "This effect limits the one after it" is hard to explain and to reorder |
| Masks measured on the canvas | They would slip off the subject with every move |
| One effect per face | Eight faces would use up all eight effects |
| `set_effects` gets and sends back masks and keyframes | Every caller that forgets them deletes them: the window, and above all the model |
| Recognise the same person again after a cut | Faces are never recognised as a certain person (§6, 2) |
| Only warn when a clip with blurred faces shows more of its file | A warning that is overlooked shows a face |
| Look for the faces again after every edit | Until that is done the face can be seen |
| Following a face live, as a property "follow" | The document would no longer say where the clip is, and nobody could correct it |

## 4. Detailed implementation

### 4.0 What is taken from plan 21

`Clip.effects`, the table in `src/document/effects.*`, `set_effects`, `EffectChain`, `effect.frag` with `picture`, `before` and `inside()`, `LayerPicture.effects` and `source_ms`, filled in two places (`src/engine/preview.cpp`, `src/export/export_video.cpp`), `ClipEffects.qml`. Compared with the code on 2027-01-01.

**How the window saves today:** with one clip selected, `ClipEffects.qml` builds the whole list anew from type, `enabled` and the four settings and sends it with mode `replace`, which empties the list first. Without the following rule every slider would delete masks and keyframes.

**What stays with an effect** (part 1 for masks, part 2 for keyframes; whichever is built first makes the rule):

- `SetEffectsParams` no longer takes the document's `Effect`, but a struct of its own, `EffectParams`: today's six fields and `was`: optional, the place of this effect in the clip's present list, from 0. So the model never sees the stored form of masks and keyframes, and the schema stays small.
- `add`: an effect that the clip has keeps its mask and its keyframes. `was` isn't allowed with `add` or `remove` (`params_invalid`).
- **The effect of `blur_faces`** (its mask has `searched`, §4.1) is never what `add` means: `add` changes the first effect of the type without `searched`, and if there is none, adds one at the end. Otherwise "add a light blur" would weaken the blur on the faces. **`remove` never takes it away** either (decided by the user): removing "blur" from ten clips must not uncover a face. If nothing else is there to remove: `nothing_to_change`, "the blur on faces stays; blur_faces with remove takes it away". `replace` takes it away if it isn't named, as every effect; the description says that it must be named with `was` to stay.
- `replace`: an entry with `was` takes over the mask and the keyframes of that effect, which must be of the same type and may be named only once (`params_invalid`). An entry without `was` takes them over from the first effect of its type that no other entry has taken, those without `searched` first. Effects that nobody takes are gone, with their masks and keyframes. `was` needs exactly one clip.
- While an amount has keyframes, `amount_percent` may not be given for that effect: `amount_is_animated` (new), "remove its keyframes with set_keyframes first". Leaving it out keeps the keyframes. This is the rule of `set_effects`; `blur_faces` replaces them (§4.4).
- **The window always sends `was`.** Otherwise, of two blurs, the second would get the mask of the first when the first is removed. It leaves out an amount that is animated.
- **With several clips selected** it sends `add` with the one effect, as now. An effect whose amount is animated on any of them can't be changed there: its sliders and its switch are disabled. "Only here" sends `set_mask` without an index and is disabled if one of the clips has two effects of this type. The panel knows only the effects of the clip selected last (its `unclear` means that this one has two of a type), so `EditorSession::selection()` goes over all selected clips for both, as it does for `animated`.
- **Blurred faces in the list:** if any selected clip has an effect with `searched`, the list has the row "Blurred faces". With several clips it has only an x, which calls `blur_faces` with `remove` (§4.4); with one clip also its settings. So "Reset", which removes everything, removes nothing that isn't shown.
- **Naming one effect:** `set_mask` and `set_keyframes` take `effect` (a type) and `effect_index` (optional, its place in the list, from 0). Without the index and with two of that type: `effect_ambiguous` (new), which lists them. An index past the end or whose effect has another type: `effect_not_found`. An index with several clips: `params_invalid`. With one clip the window always sends it.

**Tests** (`tests/cases/operations/effects.json`, and `window_test.cpp` for the panel): a mask is still there after changing a setting, switching off and on, reordering, and `add` from a selection of two clips; of two blurs of which only the second has a mask, the first is removed and the second keeps its mask; the same with amount keyframes; `add` of a blur to a clip with blurred faces adds a second blur. In the window: two clips, one with an animated amount: the slider and the switch are disabled. Part 4: `remove` of `blur` on clips with a blur and blurred faces leaves the faces blurred, also if the faces' blur is the only one; the row "Blurred faces" is there with two clips of which one has it.

### 4.1 Part 1: masks

**Document** (`document.hpp`, before `Effect`), accessors in the new `src/document/masks.hpp/.cpp`:

```cpp
/// In thousandths of the file's upright picture: 0 to 1000 is inside it.
struct AreaPlace { Ms at_ms = 0; int x = 500; int y = 500; int width = 500; int height = 500; };  // x, y: the middle
struct MaskArea {
  MaskShape shape;                    // rectangle, ellipse
  std::vector<AreaPlace> places;      // 1 to 2000, by source time, strictly increasing
  // optional, absent at the usual value:
  … corner_percent;                   // 0..50 (0) of the shorter side; rectangle only
  … rotation_degrees;                 // -360..360 (0)
};
struct Mask {
  std::vector<MaskArea> areas;        // 1 to 8; together they are one area
  … feather_percent;                  // 0..50 (0) of the picture's height; half of it on each side of the edge
  … inverted;                         // bool (false)
  … searched;                         // {start_ms, end_ms} in source time; see below
};
```

- **`searched`** is set by `blur_faces` only (part 4): the part of the file in which the places are known. Outside it the mask counts as everything: `m` is 1, whatever `inverted` says. Both ends belong to it, but `start_ms` = `end_ms` means: nowhere known, not even at this one time. Without the field: no limit. Only masks of effects may have it.
- **Times outside the file.** During a dissolve `source_ms` can be negative or past the end, while `source_frame` holds the first or last picture. For masks (`searched` and places) the time is therefore limited to 0 to the file's length first; `SourceFacts` gets `duration_ms` for this.
- **`validate_document`** (`check_effects`, `check_clips`): 1 to 8 areas; 1 to 2000 places, strictly in order, a single one at 0; all limits; no usual values stored; `searched` only on effects, with `start_ms` ≤ `end_ms`.
- `x`, `y` -1000..2000; `width`, `height` 0..3000. With one place, `at_ms` is 0 and it never moves.
- **Between places** the four numbers go in a straight line. **A width of 0 means "not there"** from that time until the next place, without a line in between, on either side. Before the first and after the last place: the same as there.
- `Clip.mask` and `Effect.mask`: optional. `has_video_properties` counts it. `same_effects` and `normal` of plan 21 include it.
- `area_at(const MaskArea&, double source_ms)` in `masks.*` returns decimals. A whole thousandth is 3.8 pixels at 4K, and a slow area would move in visible steps.

**Playback:** `VideoLayer` gets `std::optional<MaskNow> mask`, and each of its effects one too: areas as numbers from 0 to 1 at this moment, in the **drawn** picture. `VideoLayer` and `LayerPicture` hold the document's `Effect` today; both get a new struct in `scene.hpp` instead: the effect and its `std::optional<MaskNow>`.

From the file's picture to the drawn one, with `left`, `top`, `across`, `down` of the `Placement`:

- middle: `x' = (x − left) / across`, `y' = (y − top) / down`; size: `width / |across|`, `height / |down|`. `across` and `down` are negative for flips.
- The angle changes its sign if exactly one side is flipped.
- Angle, corners and soft edge are applied in target pixels, after this. So with `fit` stretch a turned rectangle stays a rectangle on the screen. "Of the picture's height" means the whole file picture as it is drawn: the drawn height `/ |down|`. "The shorter side" is that of the area in target pixels.
- An area whose width or height is 0 isn't passed on.

A clip with a mask never `covers`. That function only takes a `Placement`; its three callers need the addition: `scene.cpp` (`add_transition`) and twice `preview.cpp`.

**Drawing:**

- The clip's mask is applied **first**, before the effects: `EffectChain` runs a pass "cut out" that multiplies the picture with `m`. So a glow shines beyond a cropped edge. A clip with a mask and no effects also goes through the work picture.
- An effect's mask: in the effect's **last** pass, `result = mix(before, effect, m)`. `before` holds the picture from before the effect only for effects with more than two passes (`keeps_before` in `effect_chain.cpp`); an effect with a mask always needs it, also with one pass. It must not be given back to the pool while it is read.
- The block of `effect.frag`, and its copy in `effect.vert`, gets `vec4 area[8]` (middle and half size), `vec4 area_more[8]` (cosine, sine, corner, shape), `vec4 mask` (count, feather, inverted, has a mask). **"No mask" and "no area at the moment" differ:** without a mask `m` is 1; with a mask and count 0 it is 0, or 1 if inverted. `m` is the largest over the areas of `clamp(0.5 − d / f, 0, 1)`, where `d` is the distance to the edge in target pixels (rectangle with round corners and ellipse, formulas in [plan 24](completed/24-pictures-and-shapes.md) §4.7) and `f = max(1, feather in pixels)`; then `1 − m` if inverted. If plan 24 is built, share the two functions in a `.glsl` file.

**Operation `set_mask`:** `clip_ids` (1 to 500), `effect` and `effect_index` (§4.0; both absent: the clip itself), and either `mask` (as above; `searched` only for planned edits, §4.4) or `remove: true`. Neither or both is `params_invalid`: a missing field and `null` can't be told apart, so a forgotten `mask` must not remove anything. For the model an area takes `x_percent`, `y_percent`, `width_percent`, `height_percent` (one decimal place, with the limits of the document: place -100 to 200, size 0 to 300, because the ellipse of a large face is larger than the picture; `check_params` needs the type `number`, see [plan 24](completed/24-pictures-and-shapes.md) §4.5) instead of `places`, or `places` with timeline times. Stored: thousandths and source times.

**`areas` may be left out** if the clip or effect has a mask: then its areas and `searched` stay, and only the given ones of `feather_percent` and `inverted` change. This is how a moving mask, or one whose places lie partly outside the clip after a trim, gets another soft edge. Without a mask to change: `params_invalid`, "give areas". With `areas` the mask is new as a whole, and what is left out gets its usual value.

| Rule | When |
|---|---|
| `effect_not_found` (new) | a clip doesn't have this effect; the message lists those it has |
| `effect_ambiguous` (new) | the clip has two of this type and no `effect_index` is given |
| `mask_is_searched` (new) | new areas (without `searched`) or `inverted` for a mask with `searched`; another soft edge and removing it are allowed |
| `value_out_of_range`, `params_invalid` | limits; both or neither of place and `places`; more than one clip with `places` |
| `outside_clip` | a time in `places` outside the clip |
| `places_not_increasing` (new) | times of `places` that don't rise, checked after turning them into source times (on a slow clip two can become the same); also `searched` with its start after its end. Otherwise only `validate_document` would notice, whose error ends the agent's whole run |
| `property_not_applicable` | audio track |
| `nothing_to_change` | equal, or nothing to remove |

`properties_view.cpp` shows a mask with percent, and `"moving": true` with the count instead of more than 10 places. An effect with `searched` gets `"made_by": "blur_faces"`, also in the message of `effect_ambiguous`.

**Places in the code that are easy to miss:** `frame_drawer.mm` decides by `effects.empty()` whether a clip goes through the work picture; a mask must count too. The description of `set_effects` says "to the whole picture for the whole clip": add "unless set_mask or set_keyframes limits them".

**Other places:** sentences for the operation and the new rules in `describe.cpp`; the two tests that count the tools (`tests/operations_test.cpp`, `tests/agent_test.cpp`).

**When the clip shows something else:**

| Edit | Masks |
|---|---|
| Trim, split, slip, roll | stay as they are: source times belong to the content |
| `copy_properties` | a mask on an effect comes with `effects`; `Clip.mask` belongs to `place`, and the description says so |
| `replace_clip`, and `copy_properties` from a clip of another file | times of another file mean nothing. An area with several places keeps the one it has at the first picture shown. `searched` becomes 0 to 0, so the whole picture is blurred until `blur_faces` runs again |

**Window:** in `ClipProperties.qml` a block "Crop": none, rectangle, ellipse, square; place, size, corners, soft edge, invert. Each effect in `ClipEffects.qml` gets "Only here", which opens the same controls (`MaskEditor.qml`). A mask with several places can only be removed, inverted (not with `searched`) and given another soft edge, which the window sends without `areas`; its places can't be dragged. **Decimals:** `generic` in `editor_session.cpp` rounds every number to a whole one, so a dragged mask would jump in steps of 1 %, 38 pixels at 4K. If plan 24 hasn't changed this: `generic` keeps a number that isn't whole as a decimal, and every caller for a whole field rounds before (`ValueSlider` by default; it gets `decimals`, usually 0, and 1 for masks). On the preview the edge of the selected mask is drawn as a thin line that can be dragged by its middle and four corners: `PreviewPanel.qml` needs both ways between canvas and picture: `Q_INVOKABLE QPointF toPicture(clip_id, point)` and `fromPicture(clip_id, point)` in `EditorSession`, worked out in `src/timeline/` from `placement_of` at the playhead, without `shake`.

**Agent:** in `system_v4.md` remove "cropping" from what isn't supported, and replace "blurring only a part of the picture, such as a face" by "blurring faces or anything else that moves" (part 4 removes the faces). Otherwise two rules contradict each other. "A part of the picture": look with `view_frames`, then `set_mask` with an estimated area and generous size, and say that it is an estimate. Evaluation: "Show the second clip in a circle" (an ellipse mask that is as wide as high in pixels, ±10 %).

**Tests:** drawing on 64 × 64, white picture, ±3:

| Case | Expected |
|---|---|
| rectangle 500 × 500 in the middle | 16 to 47 white, 15 and 48 black |
| the same inverted | the other way round |
| ellipse 1000 × 1000 | middle white, corners black |
| rectangle, feather 25 % (16 px) | x 16: 135 (half, plus half a pixel); x 7 black; x 24 white |
| `invert` effect with a mask on the left half | left black, right white |
| two areas 0-250 and 750-1000 across | both white, black between |
| a clip at `x_percent` 25 | the mask moves with it |
| `fit` cover of a 128 × 64 picture, area 0-500 across | the left half of the canvas |
| places at 0 (x 250) and 1000 (x 750), time 500 | x 500 |
| places with width 0 at 1000 | there until 1000, then nothing |
| `invert` effect whose only area has width 0 now | the picture as it was |
| clip mask whose only area has width 0 now | nothing to see; inverted: everything |
| `flip_x`, area in the left quarter (0-250) | the right quarter |
| `flip_x`, a wide area turned by 30°, off the middle | the mirror picture of the same without `flip_x` |
| `invert` effect, area on the left half, `searched` 0-1000, at 1500 | the whole picture is inverted |
| the same at -200 (a dissolve before the start of the file) | only the left half is inverted |
| the same with `searched` 0-0, at 0 | the whole picture is inverted |

Then `glow` with a clip mask shines outside; export against preview; cases for every rule; only the soft edge of a mask with places outside the clip, and of one with `searched`; an area 112 % high; a mask dragged to 33.4 % in the window is stored as 334; a split and a trim keep places at source times; the schema snapshot.

**Decided while building, not confirmed by the user:** the details of the window; see the [results](results/28-masks-and-tracking.md).

### 4.2 Part 2: effects and looks that change

- `Effect` gets `amount_keyframes`: optional `std::vector<Keyframe>`, at source times. While there are some, `amount_percent` is absent. `values_of` gets the time, and `EffectValues` holds decimals, or a slowly growing blur would change in visible steps. `validate_document`: at least one keyframe, strictly in order, within the limits of the type, not together with `amount_percent`. An effect whose amount is 0 now does nothing now: `VideoLayer.effects` leaves it out per frame, so an effect for two seconds costs nothing in the rest of the clip.
- **One table of the animated properties** in `src/document/animation.*`, like that of the effects: a row has the name, the limits, the kinds of tracks, and how to read, set and clear the constant field of a clip. Everything that knows the names today reads it, so that the next property is one row:

  | Place | Today, if it is forgotten |
  |---|---|
  | `limits_of`, `can_animate` (`animation.cpp`) | throws; allows too much |
  | `has_constant` (`invariants.cpp`) | takes every unknown name for `volume_percent` and refuses keyframes for the rotation of a clip with a volume of its own |
  | `clear_constant` (`operations/support/common.cpp`) | does nothing: value and keyframes both stay, which D-033 forbids |
  | `set_clip_properties.cpp` | rotation and colours are set without ending the animation |
  | `copy_part` (`copy_properties.cpp`) | rotation and colours are copied next to an animation |
  | `add_animations` (`editor_session.cpp`) | `names.at` throws when a clip with animated rotation is selected |

- **Keyframes of an amount move like the others:** `shift_keyframes` (slip, `replace_clip`) and `copy_part` in `copy_properties.cpp` also shift `amount_keyframes`.
- **What the agent sees:** `effects_view` shows an animated amount as `amount_percent: {keyframes, value_at_start, value_at_end}`, the form that `add_animations` uses, with timeline times. Without this an effect from second 10 to 12 would look like one with the amount 0. `same_effects` compares the amount's keyframes. `keyframe_places` in `models.cpp`, which draws the keyframes on the clip's block, reads the amounts too.
- **The playhead:** the connection to `playheadChanged` in `editor_session.cpp` looks only at `clip->animations`; it must look at the amounts too, or the slider doesn't follow.
- `AnimatedProperty` gets `rotation_degrees`, `brightness_percent`, `contrast_percent`, `saturation_percent`, `warmth_percent`, for clips on video tracks. `placement_of` and `look_of` (which gets the source time) follow. Split, trim and `copy_items` need nothing.
- `Easing` gets `overshoot`: `1 + 2.70158·(t−1)³ + 1.70158·(t−1)²`, and `bounce`: with `b = 7.5625`: `t < 1/2.75`: `b·t²`; `< 2/2.75`: `b·(t − 1.5/2.75)² + 0.75`; `< 2.5/2.75`: `b·(t − 2.25/2.75)² + 0.9375`; else `b·(t − 2.625/2.75)² + 0.984375`. Values are limited to the property's limits **inside `value_at`**, which gets the limits as an argument. It is called in five places that would each have to do it otherwise (`scene.cpp` for texts, `audio_plan.cpp`, `properties_view.cpp`, `editor_session.cpp`, `animation.cpp`), and a falling `overshoot` would give a volume below 0.
- `set_keyframes` gets the property `effect_amount` and the params `effect` and `effect_index` (§4.0), allowed only with it; `effect` is needed then. Limits are those of the type's amount. `effect_not_found` and `effect_ambiguous` as above; a type without an amount (`mirror`): `setting_not_available`. At most 64 keyframes, as now.
- **Window:** a diamond next to an effect's amount, the rotation and the look sliders, as opacity and scale have now. `ValueSlider.animates` and `EditorSession::setKeyframe` work with a property name alone; for an amount they also need the index of the effect, and `selection.animated` must tell two effects apart.
- **Agent:** an effect for a moment: `set_keyframes`, `effect_amount`, `hold`: 0, the value, 0. Change the sentence of plan 21 that says to split the clip, and in `system_v4.md` "a colour for a moment only: split around the moment first"; the description of `set_keyframes` names the new properties. Evaluation: "Blur the picture only from second 10 to 12". Case 15 ("Blur the last 5 seconds", `check_blurred_end`) demands a split today; it must accept keyframes too. `Animation.value_at` in `evals/support/document.py` has a fixed list of easings and needs the two new ones.
- **Tests:** amount 0 to 100 between 0 and 1000 gives 50 at 500 and, with `overshoot`, 109 at 500, limited to 100; `bounce` at 0.5 gives 0.7656; the effect is missing from the layer at 0; splitting; `add` on an effect that has keyframes keeps them if no amount is given and is refused otherwise (§4.0); rotation keyframes on a clip with `rotation_degrees` 10 and `volume_percent` 50 are accepted and take the place of the 10; a constant afterwards ends them; slip, `replace_clip` and `copy_properties` move the keyframes of an amount.

`overshoot` at 0.5: `1 − 0.3377 + 0.4254 = 1.0877`, so 108.8 before the limit.

**Decided while building, not confirmed by the user:** see the [results](results/28-masks-and-tracking.md).

### 4.3 Part 3: green screen

Two rows in the table of plan 21 (§4.1 there), at its end, one pass each. They change opacity, so `EffectKind` gets `bool transparent`, and a clip with such an effect never `covers`.

| Type | Label | amount | others |
|---|---|---|---|
| `chroma_key` | Remove a colour | 0..100 (40): how much counts as background | size 0..100 (20): softness; hue 0..360 (120): green; 225: blue |
| `luma_key` | Remove dark or bright | -100..100 (20): above 0 removes dark, below 0 bright | size 0..100 (10): softness |

**`chroma_key`**, with `a` and `s` as in plan 21, `(cb, cr)` the BT.709 colour differences of a colour from 0 to 1 (`cb = (b − y)/1.8556`, `cr = (r − y)/1.5748`):

1. `k`: the direction of `(cb, cr)` of `hue(h)`, length 1. `q = (cb, cr)·k`; `r = abs(cross((cb, cr), k))`.
2. `e = max(0, q − r)`; `g = e / max(largest part of the colour, 0.05)`. So dark and bright green count alike.
3. `t = 0.02 + 0.3·(1 − a)`; opacity times `1 − ss(t, t + 0.01 + 0.25·s, g)`.
4. The rest of the key colour goes away: `(cb, cr) − k·e`, then back to RGB with the same `y`.

**`luma_key`:** `a > 0`: opacity times `ss(a − s/2, a + s/2 + 0.001, l)`; `a < 0`: times `1 − ss(1 + a − s/2, 1 + a + s/2 + 0.001, l)`.

Values worked out from the formulas, usual settings, colours ±3, opacity ±0.02:

| Colour | Opacity | Colour after |
|---|---|---|
| 0, 255, 0 | 0 | – |
| 60, 180, 75 (a lit screen) | 0 | – |
| 40, 140, 60 (its shadow) | 0 | – |
| 110, 150, 115 (greenish hair) | 1 | 134, 140, 139 |
| 210, 160, 130 (skin) | 1 | unchanged |
| 128, 128, 128 and 204, 51, 51 and 40, 60, 160 | 1 | unchanged |
| 40, 70, 180 (a blue screen) at hue 225 | 0 | – |
| the same at hue 240 | 0.05 | – |

So for blue the agent uses 225. **`luma_key`** with size 10, grey of the given brightness: amount 20: 0.1 gives opacity 0, 0.2 gives 0.49, 0.3 gives 1; amount -20: 0.75 gives 1, 0.8 gives 0.51, 0.86 gives 0.

Agent: "green screen" is no longer unsupported: `chroma_key` on the clip, the background on a track below; stray things at the edges with `set_mask`. Window: nothing new. By hand: a real green-screen clip, with hair, over a photo; tune the constants together with this table. Catalog: CMP-3, 4.

**Decided while building, not confirmed by the user:** the constants stay as in the table, because there was no real recording to tune them with; see the [results](results/28-masks-and-tracking.md).

### 4.4 Part 4: faces

**The layer.** `src/footage/footage.hpp`:

```cpp
/// In thousandths of the upright picture; x, y the middle.
struct FaceBox { Ms at_ms = 0; int x = 0; int y = 0; int width = 0; int height = 0; };
struct Face { int id = 0; std::vector<FaceBox> boxes; };   // one person as long as they stay in view
struct FacesData { std::vector<Face> faces; std::vector<Ms> cuts; };   // cuts: where the picture really changes
```

and `std::optional<Layer<FacesData>> faces` in `FootageLayers`. New `src/analysis/faces.hpp/.mm` (Vision; `-fobjc-arc`): pictures through `run_filters` with `fps=5:start_time=0:round=up,scale=-2:540,format=bgra`, wrapped as `CVPixelBuffer`, `VNDetectFaceRectanglesRequest` (7 ms per picture of 1920 × 1080). Vision counts `y` from the bottom.

- **Joining:** going through the times, each new box goes to the face with the largest overlap (common area / joint area) of at least 0.3 with that face's last box, if this is at most 1000 ms old; best pairs first. Otherwise it is a new face. At a cut all faces end.
- **Cuts, not shots.** The layer `shots` can't be used: `build_shots` also splits every shot over 10 s and joins those under 1 s, and doesn't say which boundaries it made. In an interview without a cut every face would end after at most 10 s, and with it the blur of a chosen person. So `shots.*` gets `detect_cuts` (the present `detect_shots` without its last line; `detect_shots` becomes `build_shots(detect_cuts(…))`), and the faces layer stores the cuts it used.
- **When a cut is seen.** The app shows the *nearest* picture of the file (`source_frame`), so the first picture of a new shot is seen up to half a picture before its own time. For places and keyframes a cut is therefore `cut_shown`: with `n` the number of the file's picture at the cut (`round(cut · rate)`), `(n − 0.5) / rate`, 1016.67 ms at 30 fps and a cut at 1033. Because it isn't a whole millisecond, and a clip can begin anywhere and have a speed (R4-1), nothing may depend on it exactly: areas of both sides overlap there, and `follow_face` asks for the first frame of the project that shows the new shot (`picture_after`, which the playback uses too). `picture_of_cut` in `face_areas.cpp` is `n`; boxes are joined with the cut's own time.
- In `analyze.cpp` `make_shots` keeps them for the faces of the same run. If `shots` was ready before, `detect_cuts` runs again. The layer `shots` stays as it is, so nobody's captions are made anew.
- Faces with fewer than 3 boxes are dropped, unless the stretch between the two cuts around them is shorter than 1000 ms. Then each box becomes the mean of itself and its two neighbours.
- `LayerName::faces`, right after `motion` in its lane and before `make_captions` (`analyze.cpp`, `run`), which waits for the network. If `detect_cuts` fails, faces are made without cuts. Then `has_work`, `describe_index` in `models.cpp` (a pending layer `faces` doesn't count while the switch below is off, or every video would be "Partly indexed" for ever), `describe`, the indexer's texts ("Finding faces"). Files without video, and photos (plan 24): skipped, like `motion`; for a photo the tools say that photos aren't searched. `start_time=0` is needed, as in `motion.cpp`, because a file's picture can begin late, and **`round=up`**, because the filter otherwise gives a picture that is up to 100 ms later than its time: at 30 fps that of 0.267 s for 0.2 s. The blur would run ahead of every moving face, and boxes near a cut would belong to the wrong shot.
- **Switch in the settings:** "Find faces in videos", on by default, with the line "Happens on this Mac. Needed to blur or follow faces." It is stored with `QSettings` like the others in `ModelSettings`, but takes effect for the next file; a search that runs is finished. `Analyzers` gets `bool faces` and `has_work` `with_faces`. Off: the layer stays pending and nothing counts it as work; faces found before stay and can be used. The tools then get a note "finding faces is turned off in the settings" instead of "still running": `FootageIndex` gets `bool faces_off`, filled by the app where it makes the indexes: for the agent, and in `EditorSession` for the menu, as in `makeCaptions`. The session doesn't know `ModelSettings`; `AppController` gives it the switch with a setter, at the start and at every change. Turned on again: the open project is searched, like one that existed before this plan (a layer nobody has tried is work). `editor-cli` always searches.

**Agent tools** in `src/agent/tools/face_tools.cpp`, planned edits like `cut_silences` except the first:

| Tool | Params | Does |
|---|---|---|
| `list_faces` (read only) | `track_id`, `start_ms`, `end_ms` | per face: id, clip, from, to, mean place and size in percent. At most 50, longest first. |
| `blur_faces` | `clip_ids` or `track_id`; `faces?` (ids; default all; only if all clips show the same file, because ids are made per file: otherwise `params_invalid`); `effect?` `blur` or `pixelate`; `amount_percent?`; `remove?` | an effect of its own (usually `blur`, amount 60, more for large faces) whose mask has an ellipse per face, 1.4 times as wide and 1.6 times as high as the box |
| `follow_face` | `clip_id`, `face?` (only for the shot it is in), `zoom_percent` 100..300 (100) | `fit` contain, a scale that covers the canvas times `zoom_percent`, and keyframes for x and y |

- **What the tools need to know about the file:** `PlannedEditTool::plan` also gets the `AssetInfo`s, for the picture's size and the file's length. That changes `planned_edits.hpp`, `tool_runner.cpp`, the window's call and the four present tools. `agent` may not include `playback`, so `face_tools.cpp` works out the size of the fitted picture itself (two lines).
- **No face, no effect** (decided by the user). If no face is seen in what the clip shows (its range, and what its transitions show before and after it), the clip gets nothing; if it has an effect with `searched` from before, that one is removed. If nothing is added, changed or removed by all this, there is no edit and no undo step; taking off an old effect is an edit that can be undone, and the answer says it (R4-2). The answer says in how many clips no face was found, as `cut_silences` does when it finds nothing. Accepted: if such a clip is trimmed or slipped later, a face can appear without a blur and without a warning.
- **With `faces`, they are added** (decided by the user): whoever is blurred already stays blurred. So "also blur the man" works, and a clip in which none of the given faces is seen stays as it is. The document doesn't know faces, so the tool works out who is blurred already: every face for which the middle of at least half of its boxes within `searched` lies in the present mask. Those and the given ones get new places together. Without `faces`: all. To blur fewer, or only one: first `remove`, then again with `faces`; the description says so.
- **`remove: true`** takes away the effect with `searched`, by `replace` with `was` for all others, one operation per clip; not together with other params (`params_invalid`). Without such an effect: nothing, with a note.
- **Strength and kind:** `effect` and `amount_percent` that are left out stay as they are, if the clip has blurred faces. "Blur the faces more" is `blur_faces` with a higher `amount_percent`; the prompt says so, because `set_effects` would put a second blur over the whole picture. If the strength has keyframes: `amount_percent` removes them and sets the one strength, in the same edit, and the answer says so ("The changing strength was replaced by 90"). Without `amount_percent` the keyframes stay, also when the faces are refreshed or the kind changes.
- **Where faces are known.** `blur_faces` stores places for the clip's range and 30 s more on both sides, within the file, and writes this range into `searched`. So the clip can be trimmed or slipped by up to 30 s and stays right. Beyond that the whole picture is blurred (§4.1), until the tool runs again. Not the whole file, because 100 clips of a long interview would store it 100 times. A face that goes on past an end of the range gets a place exactly there, in a straight line between its neighbours.
- **`searched` and `set_mask`:** the tool makes ordinary operations, so the schema of `set_mask` has `searched` in `mask` (timeline times don't reach outside the clip, so for a mask with `searched` all times are source times, and `outside_clip` doesn't apply). It must be in the schema, because params are checked against it when an edit is applied, recorded and replayed, and unknown fields are dropped without a word (`params.cpp`). Only the model doesn't get it: `tool_definitions` in `tools.cpp` takes it out, and `ToolRunner::dispatch` refuses a call of the model that has it, with `params_invalid`.
- **Its own effect.** The tool never touches another blur. If the clip has an effect of either type whose mask has `searched`, that one gets the new places, the type asked for, and is switched on. Otherwise a new one is put **at the beginning** of the list with `replace` and `was`, and one that is there but not first is moved there: `mirror`, `glitch`, `wave` and `zoom_blur` move the picture, and after them a face is no longer where the mask is. If the user moves the blur behind one of these, a face can be seen; that is accepted. With 8 effects already: a note, and nothing changes for that clip. With `faces` given, the answer says how many faces can still be seen.
- **Warning:** a new rule `faces_not_searched` in `find_issues`: a clip shows source times outside `searched`; clips and effects that are switched off don't count. Its `key` is the rule and the clip's id. Only the agent calls `find_issues`, so `item_rows` in `models.cpp` compares the clip's range with `searched` itself (one shared function in `masks.*`), and the clip's block says "Blur faces again". The agent sees it in its review round.
- **Areas for faces:** a face takes the first area that is free at its time; two faces one after the other can share an area, with a place of width 0 between them. **At a cut both sides overlap by one picture of the file:** the faces before it stay until one picture after `cut_shown`, those after it begin one picture before it, because files with a changing frame rate don't keep exactly to the calculated time. So they count as "at once" and need areas of their own. If that makes more than 8, a new face shares the area of an old one for these few pictures: one larger ellipse around both (the rectangle that holds them, times √2), so neither is seen (R4-1). More than 8 at once in one shot: the largest 8, and a note that the others can be seen.
- **Fewer places:** they are 200 ms apart (5 per second). Those that a straight line between their neighbours meets are left out, within 10 thousandths or a tenth of the box's width or height, whichever is less. Otherwise small faces would slip out of their ellipse, which has 0.2 of the width to spare on each side. Over 2000 places in an area: `searched` is made shorter on both sides, but never shorter than the clip's range. If that isn't enough: a note to split the clip, and nothing changes.
- A mask begins 200 ms before the first box and ends 200 ms after the last, so that no face is seen for a moment, but beyond a cut only by the one picture above. **Before the first and after the last place an area stays as it is there** (§4.1), so an area gets a place of width 0 at the start of `searched` if its first face isn't there yet, and one after the last place of every face that ends before the end of `searched`. "Fewer places" never leaves these out. The answer always says: faces turned away or far off may be missed, please check.
- **Following works shot by shot,** because all faces end at a cut and nobody is recognised again. A shot is here what lies between two `cuts`. In each shot of the clip: the face with the largest length × size within it; `face` decides only for its own shot. Before the face appears, in gaps and after it: its nearest place. A shot without a face: x = y = 0. The last keyframe of a shot is `hold`, and the next shot begins with a new one half a frame of the project before the first frame that shows it.
- **The place,** with canvas `W`, picture drawn `w` wide: `x_percent = −(fx − 0.5)·w / W·100`, limited to `±(w − W)/2/W·100` and ±100; the face is to stand at 40 % of the height, so `y_percent = −10 − (fy − 0.5)·h / H·100`, with limits like x. `w` and `h` are rounded like in `contain_rect` (607.5 becomes 608), and the scale is rounded up. With `flip_x` it is `1 − fx`, the same for `flip_y`. A clip with a rotation, constant or with keyframes, is refused (`params_invalid`). Keyframes for scale, x and y that the clip has already are replaced, and the answer says so.
- **Nothing to move, nothing done** (decided by the user). If after all limits neither x nor y can change by 2 or more, because the picture just fills the canvas (16:9 in 16:9 at zoom 100), there is no edit and no undo step. The menu then does nothing. The agent's answer says that nothing was changed and why, so that it doesn't report a success.
- **Zoom:** `x_percent` and `y_percent` end at ±100, so at zoom 200 a face at 0.8 of a wide video would be outside a vertical picture. The zoom is lowered to the largest at which `|fx − 0.5|·w / W ≤ 1` and `|0.1 + (fy − 0.5)·h / H| ≤ 1` hold for all places used, but not below 100; the scale to at most 1000. If it was lowered, a note says so.
- **Keyframes:** the face's place every 500 ms as the mean over ±750 ms, only from boxes of the same face in the same shot; leave out keyframes that change x and y by less than 2; `linear` between them, `ease_in_out` from the first to the second and from the last but one to the last, `hold` on the last of every shot (also if it is the only one); if over 64: every 1000 ms, then 2000 ms. Still over 64: a note to split the clip.
- **Answers:** `blur_faces` and `follow_face` belong to `planned_edit_tools()`, `list_faces` to the perception tools. `ToolRunner::planned_edit` puts everything that isn't a cut under `captions` today. It needs `PlannedEdit::made` ([plan 25](25-sound.md) §4.6; if that isn't built, add the field here): `"faces"`.
- Without the layer: a note as in the other tools. The new tools need their texts in `activity_of` (`src/agent/progress.cpp`, plan 30, if built), and the two tests that count tools change by three.

**Window:** menu Clip: "Blur faces", "Follow the face". **Prompt:** if plan 26 is built: vertical video with a speaker is `resize_project`, then `follow_face` for every main clip with a face (otherwise plan 26 adds this sentence); "Blur the face" now works; stronger or weaker: `blur_faces` with `amount_percent`; one certain person: `list_faces`, then `view_frames` at those times. Evaluation 16 of plan 21 ("Blur the face of the person" changes nothing) turns around: now it passes if a face is blurred. For this the case needs an index with a face, and `evals/support/footage.py` and `layers_json` in `evals/desktop_agent.py` the layer `faces`.

**Tests:** joining (pure function `join_faces(boxes per picture, cuts)`): one take of 25 s gives one face from beginning to end; two boxes in a stretch of 500 ms between two cuts are kept; two boxes moving side by side stay two faces; one missing for 800 ms is one face, for 1200 ms two; ids in order of time. Place reduction. Following: 1920 × 1080 in 1080 × 1920, scale 316 (so `w` = 3412.8), face at 0.7: x = −63. A 16:9 file in a 16:9 project at zoom 100: no edit. Two shots of 2 s with the face at 0.3 and 0.7, same sizes: x = 63, held until the boundary, then -63. A shot without a face between them: 0. With `flip_x` the signs turn. Zoom 200 with a face at 0.8 is lowered to 105 (`1 / (0.3·3.16)`), with a note. A take of 25 s: no keyframe with `hold` but the last. Areas: a face that appears at 3 s isn't blurred at 1 s; faces 0-2 s and 3-5 s share one, 0-3 and 2-5 don't. `searched`: clip 40-50 s of a file of 60 s gives 10-60 s; trimmed to 35 s nothing changes; a clip that is moved to 5-15 s of the file is blurred as a whole from 5 to 10 and reported by `find_issues`; `replace_clip` blurs everything; running the tool again makes it right and doesn't add a second effect; a clip without a face gets no effect, and loses an old one; `faces` with clips of two files is refused; a face 70 % high works (area 112 %); with `mirror` on the clip both copies of the face are blurred; a proposal of `blur_faces` that is applied later still has `searched`, and the model can't send it; with the switch off the layer isn't made, `has_work` is false and the note says why; a blur of the whole clip that was there before stays. **Through `scene_at`:** a 30 fps file in a project of 60 fps with a cut at 1033 ms and a face on each side: at every project frame around it the face that is shown is covered (the new one from source 1016.67 on), and `follow_face` is at the new place from the same frame; the same with five faces on each side. A file with numbered pictures: the one searched at 0.2 s is that of 0.2 s. `blur_faces` with face 1, then with face 2: both are blurred; with a face that isn't in the clip: unchanged; `amount_percent` 90 leaves one effect; with keyframes on the strength, running it without `amount_percent` keeps them, with 90 it removes them, says so, and one undo brings them back; `pixelate` after `blur` leaves one; an effect that was off is on; `remove`. A face that is only seen during the dissolve into the clip is blurred. With the switch off the library says "Indexed". The Vision part once on a picture with a face that is free to use (say where it comes from), otherwise by hand. By hand: a real interview, two people walking past each other, a crowd; a face that fills the picture, whether it can still be recognised at amount 60 (the radius doesn't grow with the face).

### 4.5 Part 5: moved

Cutting out a person is in [plan 31](31-cut-out-persons.md). How masks and faces go together with stabilising is in [plan 29](29-files-from-originals.md) §4.8a: a clip has either stabilising or masks that move. **If `set_processing` (plan 29, step 5) is built before part 1, part 1 builds that section;** if it is built before part 4, part 4 adds what concerns `blur_faces` and `follow_face`.

### 4.6 Documents, per part

`plans/results/28-masks-and-tracking.md`, a chapter per part with measurements; `DECISIONS.md`, next free numbers: "Masks are measured in the file's picture" (1), "Tracking fills in ordinary masks and keyframes" and "Where faces weren't looked for, everything is blurred" (4); AGENTS.md of the changed folders; `evals/support/document.py`; the catalog's "Now" column and stage table; the table of parts above; [README.md](README.md). When all parts are built or dropped, this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| People rely on blurred faces, and one is missed | The tool and the window say that it must be checked. Never promise anonymity. |
| 2000 places per face make projects large, because every undo step stores the whole document | The reduction in §4.4; measure the project file with an interview of 30 minutes. If over 20 MB: fewer places before anything else. |
| Masks for 8 areas slow down every effect | The loop runs over the count; without a mask it is skipped |
| Finding faces makes indexing longer | 5 pictures per second: about 20 s for 10 minutes, plus decoding. Measure; if over half the time of `motion`, take 3 per second. Measured: it is over half, but nearly all of it is decoding, so 5 stay (§6). |

## 6. Decisions and proposals

**Decided by the user on 2027-01-01** (from [round 1](critiques/28-masks-and-tracking-goldfish-round-1.md)):

- `set_effects` never touches masks and keyframes of an effect that stays (§4.0).
- One table for the animated properties (§4.2).
- Following a face chooses again in every shot; nobody is recognised again (§4.4).
- Outside the part of the file that was searched for faces, the whole picture is blurred (§4.1, §4.4).
- Cutting out persons is a plan of its own.

From [round 2](critiques/28-masks-and-tracking-goldfish-round-2.md), and the former proposals:

- **A clip without a face gets nothing** from `blur_faces`, no invisible protective effect (§4.4).
- **"Follow the face" does nothing** if the picture can't move; no zoom by itself (§4.4).
- **A switch in the settings** turns off the search for faces; on by default (§4.4).
- **The blur on faces stays** when effects are removed by type, and is shown in the list (§4.0). From [round 3](critiques/28-masks-and-tracking-goldfish-round-3.md).
- **Blurring another person adds to those blurred before** (§4.4). From round 3.
- **One fixed strength replaces a changing one** in `blur_faces`, and the answer says so (§4.4). From [round 4](critiques/28-masks-and-tracking-goldfish-round-4.md), R4-3.
- **The order:** masks, moving effects, green screen, faces.
- **Every video is searched for faces** when it is indexed, on the Mac, without sending anything. Faces are never recognised as a certain person, only followed. Their places are stored in the project file.
- **No tracking of any object** yet; only faces.
- **A clip's crop comes before its effects.** So a glow shines past the edge, a blur also softens the edge, and a vignette follows the uncropped picture. This is hard to change later, because existing projects would look different.

**Decided while building part 4, not confirmed by the user** (2027-01-02):

- **R4-1:** where nine or more areas would be needed at a cut, two faces share a larger ellipse for these few pictures. A face is never uncovered. Following changes its place with the first frame that shows the new shot, at every speed and offset.
- **R4-2:** taking off an old blur where no face is seen is an edit with an undo step; "no edit" holds only if nothing changes at all.
- **Large faces are blurred more.** At amount 60 a face that fills over half of the picture's height could still be recognised ([results](results/28-masks-and-tracking.md)). Without `amount_percent` a new blur gets a fifth of the face's height in thousandths, between 60 and 100. If that isn't enough, the answer says so.
- **5 pictures per second stay,** although finding faces takes more than half the time of `motion`. Vision needs about 13 ms per picture; the rest is decoding, which 3 per second wouldn't shorten, and the blur would follow worse.
- A face that was seen in the last second of a file is covered to its end.
- Padding of `searched` goes down in steps (30, 15, 7.5, 3.75, 1.9 s, one frame) when there are over 2000 places.
- Faces that were blurred before, and lie only outside the range searched then, stay blurred when others are added.
- `set_effects` may change the type between `blur` and `pixelate` for an effect with `searched`, if `was` names it; its mask stays.
- If x or y is the same in all places of `follow_face`, the clip gets a constant value and no keyframes.
- If someone asks for stabilising and blurred faces on one clip, the agent blurs the faces, leaves stabilising off and asks in its answer. The plan wanted a question first, but the agent can't ask during a run.
- Clips that freeze, turn around or repeat ([plan 27](27-transitions-and-time.md)): faces are blurred there, but `follow_face` changes nothing and says why, because such clips can't get keyframes. Backwards it uses two keyframes at each change of the shot instead of `hold`.
- The switch "Find faces in videos" is saved with the other settings by "Save".
