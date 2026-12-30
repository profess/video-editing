# 28: Masks, moving effects, green screen and faces

Stage H of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | master |
| status | draft |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none |
| blocked_by | The user confirms the proposals in §6. |
| next_action | Once plan 21 is built: check §4.0, then a goldfish review of part 1 |

| Part | Content | Needs | Status | Goldfish |
|---|---|---|---|---|
| 1 | Masks: crop, round corners, circle, effects on a part of the picture | plan 21 | draft | not-run |
| 2 | Effects and looks that change over time | plan 21 | draft | not-run |
| 3 | Green screen | plan 21 | draft | not-run |
| 4 | Faces: find, blur, follow | part 1 | draft | not-run |
| 5 | Cut out the person | part 1, step 1 of [plan 29](29-files-from-originals.md) | draft | not-run |

Each part is reviewed, built and committed on its own, in this order or another that respects "Needs".

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/footage`, `src/analysis`, `src/agent`, `src/app`, `tests` and `tests/cases`; [plan 21](completed/21-effect-list.md) §4 and its results. All paths are from the repo root.

## 1. Problem

An effect always covers a clip's whole picture for its whole length. "Blur the face", "only the left half", "the blur gets stronger", "take out the green" and "make it vertical and follow the speaker" aren't possible.

**Done when**

- a clip can be cropped to a rectangle with round corners or an ellipse, with a soft edge (FRM-10, 11; CMP-5 soft edge, 6 rectangle and ellipse, 7), and an effect can be limited to such an area or to everything but it (COR-21; FX-27; GFX-8 without magnifier);
- the strength of an effect, the rotation and the look can have keyframes (KEY-2 for these), with two more curves (KEY-4 in part);
- green, blue and dark or bright backgrounds can be made transparent (CMP-3, 4 without difference key);
- faces are found, can be blurred while they move (TRK-5 faces, 7, 8 faces) and followed (TRK-9, FRM-22);
- a person can be cut out without a green screen, so that text can stand behind them and the background can be blurred (CMP-10, 12; COR-22 person).

**Not included:** drawn masks and polygons, rotoscoping (CMP-8), one track cutting out another (CMP-9), objects picked by a click (CMP-11), sky (CMP-13), number plates, tracking of any point or surface (TRK-1 to 4), text or stickers that follow something (TRK-6), correcting one colour (COR-20), keyframes for effect settings other than the amount, a curve editor (KEY-5), copying keyframes (KEY-6), motion paths (KEY-9, FRM-21), captions that avoid faces (CAP-2).

## 2. Technical plan

1. **One `Mask` for both uses:** on the clip it cuts the picture; on an effect it says where the effect works. A mask has 1 to 8 areas, so several faces are one mask.
2. **Mask areas are measured in the file's picture,** not on the canvas. So they stay on their subject when the clip is moved, scaled or fitted differently.
3. **An area can move:** a list of places at source times. Tracking only fills in this list. The mask knows nothing about faces.
4. **The green screen is one more effect** in the table of plan 21.
5. **Faces are a layer of the footage index,** made once with Apple's Vision. The agent's tools turn it into ordinary operations: masks and keyframes.
6. **The cut-out of a person is a second video,** black and white, made once in the background. Finding the person takes 21 ms per picture, too long while playing.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Crop as four fields on the clip | A second mechanism next to masks, without round corners and soft edges |
| A mask as an effect in the list | "This effect limits the one after it" is hard to explain and to reorder |
| Masks measured on the canvas | They would slip off the subject with every move |
| One effect per face | Eight faces would use up all eight effects |
| Finding persons while playing | 10 ms with the fast setting (mask of 256 × 192, visibly rough), 21 ms with the medium one (512 × 384), 66 ms with the best (2016 × 1512); measured on 2026-12-30. At 60 fps there are 16 ms for everything. |
| Following a face live, as a property "follow" | The document would no longer say where the clip is, and nobody could correct it |

## 4. Detailed implementation

### 4.0 What is taken from plan 21

`Clip.effects`, the table in `src/document/effects.*`, `set_effects`, `EffectChain`, `effect.frag` with `picture`, `before` and `u`, `LayerPicture.effects` and `source_ms`, filled in two places, `ClipEffects.qml`. **Before the first part, compare these names with the code** and correct this file where it differs.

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
};
```

- `x`, `y` -1000..2000; `width`, `height` 0..3000. With one place, `at_ms` is 0 and it never moves.
- **Between places** the four numbers go in a straight line. **A width of 0 means "not there"** from that time until the next place, without a line in between, on either side. Before the first and after the last place: the same as there.
- `Clip.mask` and `Effect.mask`: optional. `has_video_properties` counts it. `same_effects` and `normal` of plan 21 include it.
- `AreaPlace area_at(const MaskArea&, double source_ms)` in `masks.*`.

**Playback:** `VideoLayer` gets `std::optional<MaskNow> mask`, and each of its effects one too: areas as numbers from 0 to 1 at this moment, in the **drawn** picture. From the file's picture to the drawn one: `x' = (x − left) / across`, the same for `y` with `top` and `down`, from the `Placement` (so `fit` cover and flips are right). A clip with a mask never `covers`.

**Drawing:**

- The clip's mask is applied **first**, before the effects: `EffectChain` runs a pass "cut out" that multiplies the picture with `m`. So a glow shines beyond a cropped edge. A clip with a mask and no effects also goes through the work picture.
- An effect's mask: in the effect's **last** pass, `result = mix(before, effect, m)`. `before`, the picture from before the effect, is bound for `glow` already; bind it for every effect with a mask. It must not be given back to the pool while it is read.
- The block of `effect.frag` gets `vec4 area[8]` (middle and half size), `vec4 area_more[8]` (cosine, sine, corner, shape), `vec4 mask` (count, feather, inverted). `m` is the largest over the areas of `clamp(0.5 − d / f, 0, 1)`, where `d` is the distance to the edge in target pixels (rectangle with round corners and ellipse, formulas in [plan 24](24-pictures-and-shapes.md) §4.7) and `f = max(1, feather in pixels)`; then `1 − m` if inverted. If plan 24 is built, share the two functions in a `.glsl` file.

**Operation `set_mask`:** `clip_ids` (1 to 500), `effect` (a type; absent: the clip itself), `mask` (as above, or `null` to remove). For the model an area takes `x_percent`, `y_percent`, `width_percent`, `height_percent` (0 to 100 of the picture, one decimal place; `check_params` needs the type `number`, see [plan 24](24-pictures-and-shapes.md) §4.5) instead of `places`, or `places` with timeline times. Stored: thousandths and source times.

| Rule | When |
|---|---|
| `effect_not_found` (new) | a clip doesn't have this effect; the message lists those it has |
| `value_out_of_range`, `params_invalid` | limits; both or neither of place and `places`; more than one clip with `places` |
| `outside_clip` | a time in `places` outside the clip |
| `property_not_applicable` | audio track |
| `nothing_to_change` | equal, or nothing to remove |

`properties_view.cpp` shows a mask with percent, and `"moving": true` with the count instead of more than 10 places. `set_effects` with `add` keeps the mask of an effect it replaces; say so in its description.

**Window:** in `ClipProperties.qml` a block "Crop": none, rectangle, ellipse, square; place, size, corners, soft edge, invert. Each effect in `ClipEffects.qml` gets "Only here", which opens the same controls (`MaskEditor.qml`). On the preview the edge of the selected mask is drawn as a thin line that can be dragged by its middle and four corners: `PreviewPanel.qml` needs the way from the canvas back to the picture; add `Q_INVOKABLE QPointF toPicture(clip_id, point)` to `EditorSession`, worked out in `src/timeline/` from `placement_of`.

**Agent:** remove "cropping" from what isn't supported. "A part of the picture": look with `view_frames`, then `set_mask` with an estimated area and generous size, and say that it is an estimate. Evaluation: "Show the second clip in a circle" (an ellipse mask that is as wide as high in pixels, ±10 %).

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

Then `glow` with a clip mask shines outside; export against preview; cases for every rule; a split and a trim keep places at source times; the schema snapshot.

### 4.2 Part 2: effects and looks that change

- `Effect` gets `amount_keyframes`: optional `std::vector<Keyframe>`, at source times. While there are some, `amount_percent` is absent. `values_of` gets the time. An effect whose amount is 0 now does nothing now: `VideoLayer.effects` leaves it out per frame, so an effect for two seconds costs nothing in the rest of the clip.
- `AnimatedProperty` gets `rotation_degrees`, `brightness_percent`, `contrast_percent`, `saturation_percent`, `warmth_percent`, for clips on video tracks. `limits_of`, `can_animate`, `placement_of` and `look_of` (which gets the source time) follow. Copying clips needs nothing.
- `Easing` gets `overshoot`: `1 + 2.70158·(t−1)³ + 1.70158·(t−1)²`, and `bounce`: with `b = 7.5625`: `t < 1/2.75`: `b·t²`; `< 2/2.75`: `b·(t − 1.5/2.75)² + 0.75`; `< 2.5/2.75`: `b·(t − 2.25/2.75)² + 0.9375`; else `b·(t − 2.625/2.75)² + 0.984375`. Values are limited to the property's limits.
- `set_keyframes` gets the property `effect_amount` and the param `effect` (a type), needed exactly with it. Limits are those of the type's amount. `effect_not_found` as above. At most 64 keyframes, as now.
- **Window:** a diamond next to an effect's amount, the rotation and the look sliders, as opacity and scale have now.
- **Agent:** an effect for a moment: `set_keyframes`, `effect_amount`, `hold`: 0, the value, 0. Change the sentence of plan 21 that says to split the clip. Evaluation: "Blur the picture only from second 10 to 12".
- **Tests:** amount 0 to 100 between 0 and 1000 gives 50 at 500 and, with `overshoot`, 109 at 500, limited to 100; `bounce` at 0.5 gives 0.7656; the effect is missing from the layer at 0; splitting; `add` on an effect that has keyframes keeps them if no amount is given and removes them otherwise.

`overshoot` at 0.5: `1 − 0.3377 + 0.4254 = 1.0877`, so 108.8 before the limit.

### 4.3 Part 3: green screen

Two rows in the table of plan 21 (§4.1 there), group "Cut out", one pass each. They change opacity, so `EffectKind` gets `bool transparent`, and a clip with such an effect never `covers`.

| Type | Label | amount | others |
|---|---|---|---|
| `chroma_key` | Remove a colour | 0..100 (40): how much counts as background | size 0..100 (20): softness; hue 0..360 (120): green; 220 to 240: blue |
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

Agent: "green screen" is no longer unsupported: `chroma_key` on the clip, the background on a track below; stray things at the edges with `set_mask`. Window: nothing new. By hand: a real green-screen clip, with hair, over a photo; tune the constants together with this table. Catalog: CMP-3, 4.

### 4.4 Part 4: faces

**The layer.** `src/footage/footage.hpp`:

```cpp
/// In thousandths of the upright picture; x, y the middle.
struct FaceBox { Ms at_ms = 0; int x = 0; int y = 0; int width = 0; int height = 0; };
struct Face { int id = 0; std::vector<FaceBox> boxes; };   // one person as long as they stay in view
struct FacesData { std::vector<Face> faces; };
```

and `std::optional<Layer<FacesData>> faces` in `FootageLayers`. New `src/analysis/faces.hpp/.mm` (Vision; `-fobjc-arc`): pictures through `run_filters` with `fps=5,scale=-2:540,format=bgra`, wrapped as `CVPixelBuffer`, `VNDetectFaceRectanglesRequest` (7 ms per picture of 1920 × 1080). Vision counts `y` from the bottom.

- **Joining:** going through the times, each new box goes to the face with the largest overlap (common area / joint area) of at least 0.3 with that face's last box, if this is at most 1000 ms old; best pairs first. Otherwise it is a new face. At a shot boundary (layer `shots`) all faces end.
- Faces with fewer than 3 boxes are dropped. Then each box becomes the mean of itself and its two neighbours.
- `LayerName::faces`, last in the lane that makes `motion`; `has_work`, `describe`, the indexer's texts ("Finding faces"). Files without video: skipped, like `motion`.

**Agent tools** in `src/agent/tools/face_tools.cpp`, planned edits like `cut_silences` except the first:

| Tool | Params | Does |
|---|---|---|
| `list_faces` (read only) | `track_id`, `start_ms`, `end_ms` | per face: id, clip, from, to, mean place and size in percent. At most 50, longest first. |
| `blur_faces` | `clip_ids` or `track_id`; `faces?` (ids; default all); `effect` `blur` (default) or `pixelate` | `set_effects` (amount 60) and `set_mask` with an ellipse per face, 1.4 times as wide and 1.6 times as high as the box |
| `follow_face` | `clip_id`, `face?` (default: longest × largest), `zoom_percent` 100..300 (100) | `fit` contain, a scale that covers the canvas times `zoom_percent`, and keyframes for x and y |

- **Areas for faces:** a face takes the first area that is free at its time; two faces one after the other can share an area, with a place of width 0 at the end of the first. More than 8 at once: the largest 8, and a note. Places nearer than 200 ms are impossible (5 per second); those that a straight line between their neighbours meets within 10 thousandths are left out. Over 2000 places: 20 thousandths.
- A mask begins 200 ms before the first box and ends 200 ms after the last, so that no face is seen for a moment. The answer always says: faces turned away or far off may be missed, please check.
- **Following,** with canvas `W`, picture drawn `w` wide: `x_percent = −(fx − 0.5)·w / W·100`, limited to `±(w − W)/2/W·100` and ±100; the same for y with the face at 40 % of the height. Take the face's place every 500 ms as the mean over ±750 ms; leave out keyframes that change x and y by less than 2; `ease_in_out`; if over 64: every 1000 ms, then 2000 ms. A jump over a shot boundary: `hold` before it.
- Without the layer: a note as in the other tools.

**Window:** menu Clip: "Blur faces", "Follow the face". **Prompt:** vertical video with a speaker: `resize_project` (plan 26), then `follow_face` for every main clip with a face; "Blur the face" now works; one certain person: `list_faces`, then `view_frames` at those times. Evaluation 16 of plan 21 ("Blur the face of the person" changes nothing) turns around: now it passes if a face is blurred.

**Tests:** joining (pure function `join_faces(boxes per picture, shot boundaries)`): two boxes moving side by side stay two faces; one missing for 800 ms is one face, for 1200 ms two; ids in order of time. Place reduction. Following: 1920 × 1080 in 1080 × 1920, scale 316 (so `w` = 3412.8), face at 0.7: x = −63. Areas: faces 0-2 s and 3-5 s share one, 0-3 and 2-5 don't. The Vision part once on a picture with a face that is free to use (say where it comes from), otherwise by hand. By hand: a real interview, two people walking past each other, a crowd.

### 4.5 Part 5: cut out the person

- [Plan 29](29-files-from-originals.md) makes files from originals. This part adds the recipe `person`: a gray video with the times of the original, 512 × 384 stretched, from `VNGeneratePersonSegmentationRequest`, quality `balanced`, one request object kept for all pictures so that it stays steady over time; H.264, quality 80. 21 ms per picture: a minute at 30 fps takes about 40 s.
- `MaskShape` gets `person`: an area without places. At most one per mask; it can stand with others (the largest counts). `LayerPicture` gets `std::optional<Picture> person`; `Preview` and the export open the second file under the clip's id with `:person` added. The shader samples it at the place in the file's picture and uses `ss(0.3, 0.7, value)`.
- Until the file is ready, the mask shows everything and the clip block says "Preparing"; the export waits, as plan 29 says.
- **Text behind a person:** the clip, the text on an overlay track above it, and a copy of the clip with the mask `person` on a video track above that. An agent tool `text_behind_person(clip_id, text_id)` makes copy (plan 22's `copy_items`, or `add_clip` with the same range), mask and mute in one step. The copy must be muted.
- **Blurred background:** effect `blur` with the mask `person`, inverted.
- Agent: remove "removing a background" from what isn't supported. Window: "Person" as a third choice in the mask editor.
- Tests: the shader with a made-up gray picture; missing file; the export refuses while the file isn't ready. By hand: a person who walks, hair, several people, 4K playback with two decoders for one clip (at most 1 % dropped at 1080p60; at 4K60 write it down).

### 4.6 Documents, per part

`plans/results/28-masks-and-tracking.md`, a chapter per part with measurements; `DECISIONS.md`, next free numbers: "Masks are measured in the file's picture" (1), "Tracking fills in ordinary masks and keyframes" (4), "A person is cut out with a second video" (5); AGENTS.md of the changed folders; `evals/support/document.py`; the catalog's "Now" column and stage table; the table of parts above; [README.md](README.md). When all parts are built or dropped, this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| People rely on blurred faces, and one is missed | The tool and the window say that it must be checked. Never promise anonymity. |
| 2000 places per face make projects large, because every undo step stores the whole document | The reduction in §4.4; measure the project file with an interview of 30 minutes. If over 20 MB: fewer places before anything else. |
| Masks for 8 areas slow down every effect | The loop runs over the count; without a mask it is skipped |
| Finding faces makes indexing longer | 5 pictures per second: about 20 s for 10 minutes, plus decoding. Measure; if over half the time of `motion`, take 3 per second. |

## 6. Proposals to confirm

1. **The order:** masks, moving effects, green screen, faces, persons.
2. **Every video is searched for faces** when it is indexed, on the Mac, without sending anything. Faces are never recognised as a certain person, only followed.
3. **No tracking of any object** yet; only faces and persons.
4. **A clip's crop comes before its effects.**
