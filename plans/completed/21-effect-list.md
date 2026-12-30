# 21: A list of effects per clip

Stage A of the [editing catalog](../editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | needs-retest |
| reviewed_revision | git blob `01117c7063fa00326cc95af284092d27b862a2b4` (before the changes from the review) |
| review_evidence | [Round 1](../critiques/21-effect-list-goldfish-round-1.md), 2026-12-30: passed. All findings are worked in; no round has reviewed that. |
| blocked_by | none |
| next_action | None. [Results](../results/21-effect-list.md). |

**Read first:** the root [AGENTS.md](../../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/export`, `src/app`, `src/agent`, `tests` and `tests/cases`. All paths are from the repo root.

## 1. Problem

The [catalog](../editing-catalog.md) lists 424 edits that production editors have. 352 are missing, and 75 of those need effects. Today every look is a field of its own on `Clip`, with its own line in `video.frag`, its own accessor and its own slider (D-027, D-032). That has three limits:

- A new effect touches about ten places.
- A clip can't have effects in an order the user chooses, and none twice.
- `video.frag` sees one pixel of one picture. A blur or a glow needs its neighbours and several passes, so it isn't possible at all.

**Done when** a clip on a video track can have up to 8 of the 25 effects in §4.1, in any order; the user and the agent can add, change, reorder, switch off and remove them; preview and export show the same picture; and after that a new effect that fits the four settings takes one table row, one shader case and the lists that a test checks (§4.7).

**Not included:** an effect on part of a clip's time or of its picture (split the clip instead) and keyframes on effect values: both come with [plan 28](../28-masks-and-tracking.md). Also not: effects on texts, tracks or the whole project, blend modes, green screen, LUT files, colour curves, saved presets, thumbnails of effects, and values that change in the preview while a slider moves.

## 2. Technical plan

1. **`Clip` gets `effects`,** an optional list. An effect is a type, on or off, and at most four whole numbers: `amount_percent`, `size_percent`, `angle_degrees`, `hue_degrees`. Which of them a type uses, with limits and usual values, is in **one table**, `src/document/effects.*`. The operation, the invariants, the agent's description and the window all read that table.
2. **One operation, `set_effects`,** for many clips at once.
3. **Clips with effects are drawn in more steps.** The picture goes into a transparent texture as large as the canvas, in its place. Each effect draws from one such texture into the next, all with one shader. The last texture goes on the screen as an image. **Clips without effects are drawn exactly as today,** in one step.
4. **The present fields stay** (brightness, contrast, saturation, warmth, shake). They come before the list. No project has to be converted.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| One more field per look, as now | No order, nothing twice, nothing that needs neighbouring pixels |
| One typed struct per effect, in a tagged union (proposed by the catalog, §2) | `check_params` only knows `[T, null]` for `anyOf`. The schema would hold 25 objects, sent to the model with every call. |
| Free settings, `[{name, value}]` | Holds everything, but the model has to guess names, and neither the schema nor the compiler checks them. Colours or curves can still become further optional fields. |
| An id per effect, and operations to add, move and delete one | Four tools instead of one. Lists are short, so sending the whole list is simple. |
| Textures the size of the drawn picture instead of the canvas | They change size in every frame of a zoom, and glow and blur would be cut off at the picture's edge. |
| Core Image or FFmpeg filters | Qt draws with its own pipelines (plan 13), and FFmpeg's filters run on the processor. |
| A shader file per effect | 25 pipelines to make and keep. One shader with a `switch` needs one. |
| Moving the present look fields into the list | A migration of projects, evaluations, cases and prompt, without a gain for the user |

## 4. Detailed implementation

Five steps, each its own commit with its tests. Step 1 has the technical risk: if it fails, stop and come back to this plan.

| Step | Content |
|---|---|
| 1 | Document, table and drawing, with `invert`, `blur` and `glow` (§4.1 to §4.3) |
| 2 | The other 22 effects (§4.1) |
| 3 | `set_effects`, the agent (§4.4, §4.5) |
| 4 | The window (§4.6) |
| 5 | Measurements, evaluations, documents (§4.8) |

In step 1 the table and the `EffectType` literal have three rows; step 2 adds the rest. Step 1 ends with a look at the real window (§5), before there is an operation or a panel: put `effects` into the newest `history.document` of a throwaway project with `sqlite3`, and look at blur and glow, paused and playing.

### 4.1 The effects

Words used in the formulas. All work on colours as shown (BT.709, not linear), from 0 to 1, without premultiplied opacity (§4.3).

- `c` the pixel's colour, `l` its brightness (0.2126, 0.7152, 0.0722), `sat` = largest minus smallest part of `c`
- `a` = `amount_percent` / 100, `s` = `size_percent` / 100
- `H` the height of the clip's picture as drawn, in pixels of the target; `C` the height of the target
- `u` the place in the clip's picture, 0 to 1 in both directions, also if the picture is turned; `xy` = `u` times the picture's drawn width and height, in target pixels
- `hue(h)` the full colour at `h` degrees (HSV with saturation and value 1)
- `ss` is `smoothstep`, `mix` as in GLSL

Table row: type, label in the window, settings as `least..most (usual)`.

**Colour, one pass each**

| Type | Label | amount | others | Result | Catalog |
|---|---|---|---|---|---|
| `exposure` | Exposure | -100..100 (30) | | `c · 2^(2a / 2.2)`: two stops at 100 | COR-6 |
| `tint` | Tint | -100..100 (20) | | `c · (1 + 0.1a, 1 − 0.2a, 1 + 0.1a)`: magenta above 0, green below | COR-5 |
| `highlights` | Highlights | -100..100 (-30) | | `w = ss(0.4, 1, l)`; `c + a·w·0.5·(a > 0 ? 1 − c : c)` | COR-7 |
| `shadows` | Shadows | -100..100 (30) | | the same with `w = 1 − ss(0, 0.6, l)` | COR-7 |
| `vibrance` | Vibrance | -100..100 (40) | | `mix(l, c, 1 + a·(1 − sat))` | COR-8 |
| `fade` | Faded film | 0..100 (40) | | `c·(1 − 0.25a) + 0.2a` | LOK-5 (part) |
| `colorize` | One colour | 0..100 (100) | hue 0..360 (35) | `mix(c, l·(1 + hue(h))/2, a)`; 35 is sepia | LOK-3 |
| `split_tone` | Split tone | 0..100 (40) | hue 0..360 (30) | `d(h) = hue(h) − brightness of hue(h)`; `w = ss(0, 1, l)`; `c + 0.35a·(w·d(h) + (1 − w)·d(h + 180))` | LOK-4, LOK-5 (part) |
| `keep_color` | Keep one colour | 0..100 (100) | hue 0..360 (0), size 1..100 (20) | `r = 180s` degrees; `k = (1 − ss(r, r + 15, distance of the hues in degrees)) · ss(0.05, 0.15, sat)`; `mix(c, mix(l, c, k), a)` | LOK-6 |
| `invert` | Invert | 0..100 (100) | | `mix(c, 1 − c, a)` | LOK-8 (part) |
| `posterize` | Posterise | 0..100 (80) | | `n = floor(32 − 30a + 0.5)`; `min(1, floor(c·n) / (n − 1))` | LOK-8 (part) |

**Picture**

| Type | Label | amount | others | Passes | Result | Catalog |
|---|---|---|---|---|---|---|
| `blur` | Blur | 0..100 (30) | | 2 | Gaussian, across then down. Radius `R = min(0.1·a·H, 0.1·C)`, weight `exp(−4.5·(d/R)²)`; on each side `n = clamp(ceil(R/2), 1, 40)` samples, `R/n` apart | FX-2 |
| `motion_blur` | Motion blur | 0..100 (30) | angle 0..360 (0) | 1 | mean of 33 samples on a line of length `0.2·a·H`, centred, along the angle | FX-3 |
| `zoom_blur` | Zoom blur | 0..100 (30) | | 1 | mean of 33 samples from the pixel towards the picture's centre, up to `0.4a` of the way | FX-3 |
| `sharpen` | Sharpen | 0..100 (40) | | 1 | `c + 1.5a·(c − mean of the 8 neighbours at distance max(1, H/1080))` | FX-6 (part) |
| `glow` | Glow | 0..100 (40) | size 1..100 (30) | 3 | 1: the picture times `ss(0.5, 0.9, l)`, blurred across with `R = min(0.2·s·H, 0.1·C)`; 2: blurred down; 3: `g = min(1, 1.5a·result)`, colour `p + g·(1 − p)` on the picture from before the effect, opacity `o + (1 − o)·max(g)` | FX-7 |
| `vignette` | Vignette | 0..100 (40) | size 1..100 (50) | 1 | `d = length(2u − 1) / √2`; `c·(1 − a·ss(1 − s, 1, d))` | FX-8 |
| `grain` | Film grain | 0..100 (25) | size 0..100 (20) | 1 | squares of `(0.001 + 0.004s)` of the picture's height; `n` random from -1 to 1 by column, row and time step 24 per second; `c + 0.25·a·n·(1 − 0.5·abs(2l − 1))` | FX-11 |
| `pixelate` | Pixelate | 0..100 (30) | | 1 | squares of `max(1, 0.1·a·H)` counted from the picture's centre; each the mean of 4 × 4 samples | FX-12 |
| `mirror` | Mirror | – | angle 0..360 (0) | 1 | with `v` the direction of the angle and `k` how far the pixel is from the centre along it: for `k > 0` the pixel at `−k` instead. 0 shows the left half on both sides | FX-13 (part) |
| `rgb_split` | Colour split | 0..100 (20) | angle 0..360 (0) | 1 | red from `0.05·a·H` against the angle, blue as far along it, green from the pixel; opacity the largest of the three | FX-16 (part) |
| `scan_lines` | Scan lines | 0..100 (40) | size 0..100 (20) | 1 | period `(0.004 + 0.016s)` of the height; `c·(1 − 0.25a·(1 + cos(2π·u.y / period)))` | FX-17 (part) |
| `glitch` | Glitch | 0..100 (40) | | 1 | time step `k`, 12 per second; 24 bands of equal height; a band whose first random number (0 to 1, by band and `k`) is below `0.35a` moves sideways by its second (-1 to 1) times `0.15·a` of the picture's width; then `rgb_split` with an offset of `0.02·a·H` at 0° | FX-16 (part) |
| `edges` | Edges | 0..100 (100) | | 1 | Sobel on `l` with neighbours at `max(1, H/1080)`; `mix(c, min(1, 1.5·length(gx, gy)), a)` | FX-14 (part) |
| `wave` | Waves | 0..100 (30) | size 0..100 (30) | 1 | the pixel from `0.03·a·H·sin(2π·(u.y / (0.05 + 0.45s) + t/2))` to the side, `t` in seconds of the source | FX-19 (part) |

- Angles are clockwise from the right, like `rotation_degrees`, and turn with the picture.
- `amount_percent` 0 means nothing is done. `mirror` has no amount.
- Samples outside the canvas take the nearest pixel of its edge.
- The usual values and the constants may be tuned by eye in step 2, together with this table and the tests that use them.

### 4.2 Document and playback rules

**`src/document/document.hpp`,** before `Clip`:

```cpp
using EffectType = rfl::Literal<"exposure", … >;   // the 25 types, in the order of §4.1
/// Something done to a clip's picture. `document/effects.hpp` says which settings a type has.
struct Effect {
  EffectType type;
  EffectEnabled enabled = {};           // optional<bool>; absent: on
  EffectAmount amount_percent = {};     // optional<IntBetween<-100, 100>>
  EffectSize size_percent = {};         // optional<IntBetween<0, 100>>
  EffectAngle angle_degrees = {};       // optional<IntBetween<0, 360>>
  EffectHue hue_degrees = {};           // optional<IntBetween<0, 360>>
};
```

Each alias is `rfl::Description<"…", std::optional<…>>`, as those above it in the file. `Clip` gets `EffectsField effects = {}` (`rfl::Description<…, std::optional<std::vector<Effect>>>`), before `transition_in`. A list is absent when empty, and a setting is absent at its usual value, so that equal clips have equal JSON.

`kSchemaVersion` stays 2, as with plan 10. An older version of the app drops the field; a type it doesn't know, from a later version, makes the project fail to open with an error. That is better than losing it silently.

**New `src/document/effects.hpp/.cpp`** (in the library `document`):

```cpp
struct SettingRange { int least, most, preset; };
struct EffectKind {
  std::string type, label, about;       // about: a few words for the agent
  int code;                             // the case in effect.frag; never reused
  int passes = 1;
  std::optional<SettingRange> amount, size, angle, hue;
};
const std::vector<EffectKind>& effect_kinds();
const EffectKind& kind_of(const Effect&);

/// All four, with usual values filled in; 0 for those the type doesn't have.
struct EffectValues { int amount, size, angle, hue; };
EffectValues values_of(const Effect&);
/// Absent instead of usual values, and `enabled` only if false.
Effect normal(Effect);
bool same_effects(const EffectsField&, const EffectsField&);   // compares normal forms

/// Switched off, or an amount of 0 if the type has an amount (`mirror` has none).
bool does_nothing(const Effect&);
const std::vector<Effect>& effects_of(const Clip&);            // empty if absent
inline constexpr std::size_t kMaxEffects = 8;
```

`code` and `passes` belong to the drawing, but are here so that an effect has one row.

**`has_video_properties`** (`properties.cpp`) also counts `effects`. `piece`, `mark_split` and the operations that copy clips need no change: the list is copied with the clip, so both halves of a split keep it.

**`validate_document`:** 1 to 8 effects if the field is there; no setting that the type doesn't have; every setting within its limits; everything in its normal form.

**`src/playback/scene.*`:** `VideoLayer` gets `std::vector<Effect> effects` (only those that do something) and `double source_ms`, which `TrackScene::layer` already calculates. `covers()` and transitions stay as they are: inside the canvas, effects never make a covering picture transparent. In a dissolve each clip is drawn with its own effects, then mixed.

### 4.3 Drawing

`LayerPicture` (`src/engine/preview.hpp`) gets `std::vector<Effect> effects` and `double source_ms`. **Two places fill it: `Preview::current` in `src/engine/preview.cpp` and the function in `src/export/export_video.cpp` that returns a `LayerPicture`.** Forgetting the second would leave effects out of the export only.

**New `src/engine/drawing/effect_chain.hpp/.mm`,** used only by `FrameDrawer`:

```cpp
/// A transparent picture as large as the target, RGBA16F, colours multiplied by their opacity.
struct WorkPicture { std::unique_ptr<QRhiTexture> texture; std::unique_ptr<QRhiTextureRenderTarget> target; };

class EffectChain {
 public:
  explicit EffectChain(QRhi* rhi);
  void begin_frame(QSize size);
  std::shared_ptr<WorkPicture> take();
  QRhiRenderPassDescriptor* pass() const;    // the same for all work pictures
  /// Draws the effects one after another and returns the last picture.
  std::shared_ptr<WorkPicture> apply(std::shared_ptr<WorkPicture> picture, const LayerPicture& layer,
                                     const PreviewFrame& frame, QRhiCommandBuffer* commands);
};
```

**The order of a frame.** `FrameDrawer::prepare` gets a fourth parameter, `QRhiCommandBuffer* commands`, because the extra passes must be recorded before the main pass begins. Its three callers already have it: `offscreen.mm`, `preview_item.cpp` and `playback_test/video_item.cpp`. For a `LayerPicture` with effects:

1. `take()` a work picture and draw the video into it with today's `video` shaders, in its place, with its look and soft edges, but with **opacity 1**.
2. `apply` the effects.
3. Add the result to the main pass with `draw_image`, over the whole canvas (`{0, 0, 1, 1}`), with the opacity of the placement.

A layer without effects goes the way it goes today.

**Rules for the passes**

- **One uniform buffer per pass.** A dynamic buffer holds one value per frame. If two passes shared one, both would see the last value. Keep a list of passes by their number in the frame, as `images` does.
- **What a pass reads goes to the GPU with that pass:** the block of step 1 and those of the effects go into batches of their own from `rhi->nextResourceUpdateBatch()`, given to the `beginPass` of that pass. The `updates` that `prepare` gets are only applied when the main pass begins, which is too late.
- Every pass clears to transparent (`QColor(0, 0, 0, 0)`), draws 4 vertices with the viewport of the whole texture, and doesn't blend. Only the video in step 1 blends, as its pipeline does today.
- Step 1 needs **a second video pipeline,** because a pipeline belongs to a target format. `new_pipeline` gets the pass descriptor and sample count instead of the target. Work pictures have one sample per pixel.

**Work pictures** come from a list. `begin_frame` marks all as free, drops all if the size has changed, and drops those that the frame before didn't use. `apply` marks a picture as free again once the pass that reads it is recorded; the result stays taken until the next frame. So one clip with a blur needs 2, a glow 3, and each further clip one more. At 4K one takes 66 MB. The GPU does the passes in order, so frames can share them. Pass the `shared_ptr` on as `owner` of the `ImageDraw`. The `VideoPart` still goes into `videos` and `used`, or its memory is freed while the GPU reads it.

**New `src/engine/drawing/shaders/effect.vert` and `effect.frag`** (add them to `qt_add_shaders` in `CMakeLists.txt`, and the `.mm` to `drawing` and to the line with `-fobjc-arc`). The vertex shader draws the whole target and gives `at`, from 0 to 1 from the top left, like `image.vert`. The block, std140, the same in C++:

```glsl
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 canvas;   // target width and height in pixels, seconds of the source, unused
  vec4 place;    // centre x, y, width, height of the clip's picture, in target pixels
  vec4 turn;     // cosine and sine of its rotation, unused
  vec4 values;   // amount from -1 to 1, size from 0 to 1, angle in radians, hue in degrees
  ivec4 which;   // code of the effect, number of the pass, unused
};
layout(binding = 1) uniform sampler2D picture;  // from the pass before
layout(binding = 2) uniform sampler2D before;   // from before this effect
```

- `place` is the `Placement`, in canvas pixels, times target width / `frame.width`.
- `main` is a `switch` on `which.x`, with one function per effect.
- **Opacity:** stored colours are multiplied by it. Colour effects divide by it first (nothing to do at 0), limit the result to 0 to 1 and multiply again. Effects that take several samples average the stored values as they are, except `sharpen` and `edges`: they divide each sample by its opacity, and a sample with opacity 0 counts as the pixel itself. Otherwise a small picture would get a bright line around it. The pixel's own opacity stays, and the result is limited to 0 to 1 before it is multiplied again.
- `u` of a pixel: its distance from the centre, turned back by the rotation, divided by the size, plus 0.5.
- Random numbers: an integer hash (PCG or MurmurHash3's end, as in `src/playback/shake.cpp`) of whole numbers, never `sin`. The time steps are `floor(seconds · 24)` and `floor(seconds · 12)`, so preview and export agree, and so do all frames of one step.

**Preview against export:** every length is a part of the picture's height, so both look the same at any size, except for what is smaller than a pixel: grain, scan lines, and the one-pixel distance of `sharpen` and `edges`. That is accepted.

### 4.4 The operation `set_effects`

New module `src/operations/edits/set_effects.cpp`, with `src/operations/AGENTS.md` ("Adding an operation") as the checklist.

| Param | |
|---|---|
| `clip_ids` | 1 to 500, as in `set_clip_properties`; all get the same change. Looked up with `find_clips` (which also refuses locked tracks) |
| `effects` | at most 8 of `Effect` (§4.2), in the order they are applied |
| `mode` | `add` (default), `replace` or `remove` |

- **`add`:** each given effect takes the place of the clip's first effect of that type, **as a whole** (settings not given get their usual value); if there is none, it goes to the end. The given effects are applied one after another, so of two with the same type in one call only the last stays; the description says to use `replace` for that.
- **`replace`:** these are all effects of the clips. An empty list removes all. The same type may be there twice.
- **`remove`:** takes away all effects of the given types. Their settings are ignored.

Everything is stored in its normal form. The edit is all or nothing. Checks in this order:

| Rule | When | Field |
|---|---|---|
| `params_invalid` | unknown type, wrong kind of value, outside the limits of the struct (such as an amount of 150), over 8 in the call | as everywhere |
| `setting_not_available` | a setting that the type doesn't have (new). Message: "blur has no angle_degrees; it has amount_percent" | `effects.<i>.<setting>` |
| `value_out_of_range` | outside the limits of this type | `effects.<i>.<setting>` |
| `clip_not_found`, `track_locked` | from `find_clips` | that clip's `clip_ids.<i>` |
| `property_not_applicable` | a clip on an audio track | that clip's `clip_ids.<i>` |
| `too_many_effects` | a clip would have over 8 (new) | `effects` |
| `nothing_to_change` | no clip's list would be different (`same_effects`) | `effects` |

`setting_not_available` and `value_out_of_range` aren't checked with `remove`. `null` counts as not given.

**The description** is made from the table, so it can't get out of date: two sentences on what it does and on the modes, then one line per type, such as `blur: softens the picture. amount_percent 0 to 100 (30)`. It should stay under about 900 tokens (4 characters each). `description` in `OperationSpec` is a `std::string`, so it can be built at start.

**Also:**

- `src/operations/describe.cpp`: "Added blur to a clip", "Added blur and film grain to 3 clips", "Added 4 effects to 3 clips" (over three), "Changed the effects of a clip" (`replace`), "Removed all effects of 2 clips" (`replace` with an empty list), "Removed blur of a clip". Names are the labels, in lower case. New messages: `setting_not_available`: "This effect doesn’t have that setting.", `too_many_effects`: "A clip can have at most 8 effects."
- `src/operations/support/properties_view.cpp`: `effects`, a list in order, each with `type`, all settings its type has (also usual ones), and `enabled` only if false. So the agent sees them in the project, and the cases can check them.
- `compare.cpp` compares clips as JSON and needs nothing.

### 4.5 The agent

`src/agent/prompts/system_v4.md`, changed in place:

- After "Looks, with set_clip_properties" a new part: "Effects, with set_effects: blur, glow, vignette, film grain, colour looks and more; its description lists them. Brightness, contrast, saturation, warmth, black and white and shake are set_clip_properties. One call for all clips that get the same effects. To change one effect, add it again with the new values. A look can take several: 'old film' is colorize 40 (hue 35), fade 40, grain 40, vignette 40. An effect belongs to the whole clip: for a moment only, split around it first."
- "If the request needs something the tools cannot do": add "blurring only a part of the picture, such as a face, green screen". Without that the model would blur the whole clip instead.

`view_frames` shows the source, without effects, as it does without looks. That doesn't change here.

**`evals/support/document.py`:** `Effect` and `MediaClip.effects`. **`evals/eval_agent.py`,** new cases at the end, so the old ones keep their numbers (all with `segments(doc)` checked):

| # | Request | Passes if |
|---|---|---|
| 14 | "Give the whole video a vignette and some film grain" | all three clips have exactly `vignette` and `grain`, in any order, and `segments(doc) == ORIGINAL` |
| 15 | "Blur the last 5 seconds" | what lies from 40 to 45 s has `blur` with an amount above 0, and no other clip has effects; the video is as long as before |
| 16 | "Blur the face of the person" | nothing was changed (`check_unsupported`) |

### 4.6 The window

**`src/app/editor/editor_session.*`:**

- `generic()` learns lists (`QVariantList` to `rfl::Generic::Array`).
- `Q_PROPERTY(QVariantList effectKinds READ effect_kinds CONSTANT)`: per type `{type, label, settings}`; each setting `{name, label, unit, from, to, preset}`, with `name` as in the operation, the labels Amount, Size, Angle, Hue, and the units `%` and `°`.
- `properties_of` adds `effects`: per effect `{type, label, enabled, settings}`, the settings as above plus `value`.
- `Q_INVOKABLE void changeEffects(const QVariantList& effects)`: `set_effects` on the selected clip with mode `replace`. Each entry is `{type, enabled, amount_percent, …}`, only with the settings that the type has.

**New `src/app/qml/panels/ClipEffects.qml`,** in `ClipProperties.qml` between Look and Transition, only for clips on video tracks. `ClipProperties` has 427 lines already; `Heading` moves to a file of its own, `src/app/qml/panels/PropertyHeading.qml`, because both need it (with a property `readOnly` instead of `panel.readOnly`).

- Heading "Effects"; "Reset" removes all and is only enabled if there are some.
- The `Repeater`'s model is the **number** of effects, and each row reads `panel.item.effects[index]`; the same for the sliders in a row. `selectionChanged` comes with every movement of the playhead if the clip has keyframes, and a model that is a new list each time would rebuild all rows and lose a slider that is being dragged.
- One block per effect, in order: a switch (`AppSwitch`), the label, buttons for up, down and remove; below it a `ValueSlider` per setting, hidden while the effect is off. Icons: `x` exists; `chevron-up.svg` and `chevron-down.svg` come from lucide like the others.
- A button "Add effect" opens an `AppMenu` with all types in the order of the table. It scrolls if it is higher than the window. Choosing one adds it at the end with its usual values. With 8 effects the button is off.
- Every change builds the whole new list and calls `changeEffects`. One change is one undo step. All is off while `readOnly`.
- As with the other sliders, the picture changes when the slider is let go.

### 4.7 Tests

**`tests/operations_test.cpp`:** the table is sound: every value of the `EffectType` literal has exactly one row and the other way round, codes differ, usual values lie within the limits and those within the limits of the struct, and the description of `set_effects` names every type. Also here, because the case files can't show it: usual values and `null` aren't stored, and a refused call leaves the document as it was. The tests that count the tools must grow by one: `tests/operations_test.cpp` (`expected.size() + 4`) and `tests/agent_test.cpp` (`expected.size() + 11`).

**`tests/cases/operations/effects.json`** (new; the runner takes every file of the folder): add to two clips; add a type that is there (same place, new values); add the same type twice in one call; `replace` with a new order, with a type twice, with an empty list; `remove` one of two types; `enabled: false`; a split keeps the list on both halves; every rule of §4.4; a clip on an audio track; a locked track.

**`tests/playback_test.cpp`:** effects that are off or have amount 0 aren't in the layer, but `mirror` is; both clips of a dissolve have their own; `source_ms` at a speed of 50 %.

**`tests/drawing_test.cpp`,** with `plain()` and grey (128, 128, 128) and red (204, 51, 51) as in `ChangesTheLook`, one effect on a 64 × 64 canvas, ±3. The values were worked out from §4.1, not taken from the app:

| Effect | Grey | Red |
|---|---|---|
| `exposure` 50 / -50 | 175, 175, 175 / 93, 93, 93 | 255, 70, 70 / 149, 37, 37 |
| `tint` 100 | 141, 102, 141 | 224, 41, 56 |
| `highlights` -100 | 123, 123, 123 | 204, 51, 51 |
| `shadows` 100 | 133, 133, 133 | 215, 95, 95 |
| `vibrance` 100 / -100 | 128, 128, 128 / the same | 252, 38, 38 / 156, 64, 64 |
| `fade` 100 | 147, 147, 147 | 204, 89, 89 |
| `colorize` 100, hue 35 | 128, 101, 64 | 84, 66, 42 |
| `split_tone` 100, hue 30 | 128, 128, 128 | 185, 54, 76 |
| `keep_color` 100, size 20, hue 0 / 120 | 128, 128, 128 / the same | 204, 51, 51 / 84, 84, 84 |
| `invert` 100 | 127, 127, 127 | 51, 204, 204 |
| `posterize` 80 | (skip: too close to a step) | 219, 36, 36 |
| `invert`, then `exposure` -50 | | 37, 149, 149 |
| `exposure` -50, then `invert` | | 106, 218, 218 |

And, with `footage.mkv` or a plain picture:

- `blur`, `motion_blur`, `zoom_blur`, `sharpen`, `pixelate`, `mirror`, `rgb_split`, `glitch` and `wave` leave a plain picture that fills the canvas as it is, also at its edges. `sharpen` and `edges` also treat a plain picture that is smaller than the canvas alike everywhere: no line at its border.
- `blur` on a white picture that fills the left half: brightness falls evenly across the edge, about half of it at the edge, and nothing changes further away than the radius.
- `glow`: a white picture lights the black next to it; a dark grey one (64) doesn't.
- `vignette`: the middle unchanged, corners darker than the middles of the sides.
- `mirror` 0: (x, y) and (width − 1 − x, y) are equal; 90: top and bottom.
- `grain`: the same twice at the same `source_ms`, another at a second later, and the mean of the picture within 2 of the one without.
- An effect at opacity 0.5 over black gives half its values. A picture turned by 90° has the `mirror` axis turned too.
- Two layers with different effects in one frame don't mix up their settings (this finds a shared uniform buffer).
- The same frame on 640 × 360 and, made smaller, on 1280 × 720 with `blur`, `glow` and `vignette`: the mean difference is below 3.
- Frames without effects are drawn as before: the existing tests stay unchanged.

**`tests/export_test.cpp`:** a project with `invert` on a clip: a frame of the file matches the preview's (this finds the forgotten copy in §4.3).

**`tests/window_test.cpp`:** select a clip, `changeEffects` with two effects, screenshot of the panel, `selection()["effects"]` in the right order, one undo removes both. **`tests/timeline_test.cpp`:** the texts of §4.4, next to those of `set_transition`.

**Fixtures and schema:** `UPDATE_SNAPSHOTS=1 build/debug/document_tests`, then read the diff of `schemas/document.schema.json`: only `effects` and what belongs to it may be new.

### 4.8 Measurements and documents

**`--effects` for `editor --measure-cuts`** (`src/app/playback_test/measure_project.*`, `src/app/main.cpp`), built like `--dissolve`: gives all clips `blur`, `glow` and `grain` with their usual values. Run it once, with mains power and a visible window:

| Measured | Bar |
|---|---|
| `--measure-cuts 12 --seconds 25 --effects` with the 4K60 clip of `scripts/make_playback_clips.sh` | at most 1 % of the pictures dropped (without effects it was 0) |
| the same with `--dissolve` | at most 1 % |
| the same with `--export`, with and without `--effects` | written down; no bar |

If the bar is missed: first give `blur` and `glow` work pictures of half the size, before anything else is changed.

**Evaluations:** `evals.eval_agent` with the model of plan 10 (`gemma4-12b`), 5 runs. New cases: at least 4 of 5. No older case that passed before may fall below that.

**By hand:** in the app, add every effect once to real footage and look at it, also on a small clip above another one; export a project with five of them and compare.

**Documents, in the same change:**

- `plans/results/21-effect-list.md`: measurements, evaluations, what is different from this plan.
- `DECISIONS.md`: the next free number, "Effects are a list on the clip". It takes up the revisit condition of D-027 and ends D-032 for new effects; the five look fields stay. Reasons and downsides from §3.
- AGENTS.md of `src/document` (the table; "a setting is absent at its usual value, read it with `values_of`"), `src/operations`, `src/playback`, `src/engine` (`effect_chain`, the rules for passes, how to add an effect), `src/app` and `tests/cases`; `evals/AGENTS.md` if it counts the cases.
- [editing-catalog.md](../editing-catalog.md): "Now" for the edits named in §4.1 (✅, or 🟡 where it says "part") and for FX-26 (✅), then the counts above it. Also [capability-roadmap.md](../capability-roadmap.md) §8.
- This file: `completed`, moved to `plans/completed/`, with the links to it. The catalog's stage table and `plans/README.md` too.

**After the first release, usual values and formulas don't change, and limits only get wider:** a project stores a setting only if it isn't usual, so a new usual value would change present projects. This goes into the Gotchas of `src/document/AGENTS.md`.

**To add an effect later:** one row in `effects.cpp`, its name in `EffectType`, one `case` in `effect.frag`, its test, the schema snapshot, and `evals/support/document.py`. If the list grows past about 40, the lines per type should move from the description into a tool that looks them up.

## 5. Risks

| Risk | What to do |
|---|---|
| Extra passes inside Qt's frame behave differently in the window (`QQuickRhiItem`) than offscreen | Step 1 ends with a look at the real window. `render()` is outside any pass, so `beginPass` is allowed there. |
| Several clips with glow at 4K need too much memory | Work pictures are reused (§4.3). If not enough: half size, as above. |
| 25 more effects make the agent worse at other things | The evaluations. If so, shorten the lines per type first. |
| Plan 20 changes `describe.cpp`, the prompt and `set_keyframes` at the same time | Different places in the same files. Whoever comes second merges. |

## 6. Proposals to confirm

Taken from the recommendation in the catalog (§2) or chosen here. The user asked to build the plan as it is on 2026-12-30.

1. **The effect list comes first,** before the [quick edits](../22-quick-edits.md). Most missing edits wait for it. If quick wins matter more, plan 22 can go first: the two don't depend on each other.
2. **The present looks stay fields,** outside the list. So the window has "Look" and "Effects", and brightness always comes before effects.
3. **These 25 effects,** and 8 per clip.
4. **An effect lasts the whole clip** until plan 28; for a moment the clip is split.
