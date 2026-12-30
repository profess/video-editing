# 27: More transitions, and speed that changes

Stage G of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none |
| blocked_by | The user confirms the proposals in §6. |
| next_action | Goldfish review of part 2; of part 1 once plan 21 is built |

| Part | Content | Status | Goldfish |
|---|---|---|---|
| 1 | Seventeen transitions (§4.1 to §4.4) | draft | not-run |
| 2 | Speed ramps, reverse, freeze, loops (§4.5 to §4.9) | draft | not-run |

The parts don't depend on each other. Each is reviewed, built and committed on its own.

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/export`, `src/footage`, `src/agent`, `src/app`, `tests` and `tests/cases`; for part 1 also [plan 21](completed/21-effect-list.md) §4.3. All paths are from the repo root.

## 1. Problem

There are three transitions for pictures: dissolve, dip to black and dip to white. They only change opacity; a transition that moves or cuts the pictures isn't possible. And a clip has one speed from start to end, always forwards.

**Done when**

- the 17 transitions of §4.1 work in the window, for the agent and in the export (TRN-4, 7, 8, 9, 10 with a noise picture, 11, 12, 13, 14 spin only, 16, 17 flash only; TRN-6 the curve);
- a clip can speed up and slow down smoothly, run backwards, stop at a picture, go on repeating or go forwards and back (TIM-3, 4, 5, 6, 7 in part, 11; CUT-13).

**Not included:** where a transition lies (it stays centred on the cut), warp and liquid (TRN-15), light leaks from pictures, 3D (TRN-18), masked reveals and stingers from files (TRN-19, 20), transitions on texts (TRN-23), favourites (TRN-25), repeated jump cuts (TIM-8), blended and made-up frames (TIM-9, 10: [plan 29](29-files-from-originals.md)), sound of clips whose speed changes.

## 2. Technical plan

1. **A transition gets both pictures.** The outgoing and the incoming clip are each drawn into a work picture of plan 21; a new shader mixes the two. The three present transitions stay as they are, because they are right and cheap.
2. **One table of kinds,** like that of the effects. A new transition is a row and a case in the shader.
3. **Transitions that only change each picture** (blur, glitch) use the effects of plan 21 and need no shader code.
4. **A changing speed is a list of points** in `Retime`: at this moment of the clip, this source time; straight lines between. Ramps, reverse, freeze and loops are all such lists. One operation works them out, so neither the model nor the window calculates (D-034).

## 3. Alternatives

| Alternative | Why not |
|---|---|
| FFmpeg's `xfade` | It runs on the processor, in the export only |
| Each transition as keyframes on place and effects | Many keyframes per cut, which later cuts would break |
| Speeds with curves in the document instead of points | Every question ("which source time is now?") would need integrals, in many places. Lines need one multiplication. |
| Speed as a keyframed property | A clip's length would depend on its animation, and cutting it would change it |
| A freeze as a new picture file | A file for every freeze, and it couldn't be undone |

## 4. Detailed implementation

### 4.1 Part 1: the transitions

`p` is the progress from 0 to 1 after the curve; `A` the outgoing picture, `B` the incoming one, both as large as the canvas, colours multiplied by opacity; `u` the place on the canvas from 0 to 1; `v` the direction of the angle (0 to the right, 90 down); `ss` is `smoothstep`; outside its canvas a picture is transparent, or mirrored where it says so.

**Wipes** have one rule: `B` where `m = 1 − ss(p·(1 + s) − s, p·(1 + s), w)`, `s = 0.02`; result `mix(A, B, m)`. They differ in `w`:

| Type | Label | Angle (usual) | `w` |
|---|---|---|---|
| `wipe` | Wipe | 0..360 (0) | `dot(u − 0.5, v) / (abs(v.x) + abs(v.y)) + 0.5` |
| `clock_wipe` | Clock | – | angle of `u − 0.5` in pixels, clockwise from the top, / 360 |
| `barn_doors` | Barn doors | 0..360 (0) | `2·abs(w of wipe − 0.5)` |
| `iris` | Circle | – | distance from the middle in pixels / half the canvas diagonal |
| `blinds` | Blinds | 0..360 (90) | `fract(10 · w of wipe)` |
| `noise_wipe` | Cloudy | – | value noise with 6, 12 and 24 cells across the width, weights 4:2:1, stretched to 0..1; `s = 0.15`; whole-number hash as in plan 21 |

**Movements,** `d` is the direction as a full canvas width or height; only 0, 90, 180 and 270:

| Type | Label | Angle (usual) | Curve | Result |
|---|---|---|---|---|
| `push` | Push | (180) | ease_in_out | `A` at `u − d·p`, `B` at `u + d·(1 − p)`, side by side. 180: to the left |
| `slide` | Slide over | (180) | ease_out | `B` at `u + d·(1 − p)` over `A`, which stands still |
| `whip` | Whip pan | (180) | ease_in_out | `push`, as the mean of 17 samples along `d` over a length of `0.25·sin(π·p)` |
| `zoom_in` | Zoom in | – | ease_in_out | `A` enlarged by `1 + p`, `B` by `0.6 + 0.4p`, about the middle, mirrored outside; `mix(A, B, ss(0.35, 0.65, p))` |
| `zoom_out` | Zoom out | – | ease_in_out | `A` by `1 − 0.4p`, `B` by `2 − p`; otherwise the same |
| `spin` | Spin | – | ease_in_out | `A` turned by `90p` degrees, `B` by `−90(1 − p)`, in pixels about the middle, mirrored outside; `mix(A, B, ss(0.4, 0.6, p))` |

**Light and colour:**

| Type | Label | Result |
|---|---|---|
| `dip_to_color` | Dip to a colour | like `dip_to_black` with `color` (usual `#000000`). No shader: `SolidLayer` gets a colour instead of `white`. |
| `film_dissolve` | Film dissolve | mixed in linear light: `(mix(A^2.4, B^2.4, p))^(1/2.4)`, opacity mixed as usual |
| `flash` | Flash | `mix(A, B, ss(0.45, 0.55, p))`, plus `(1 − abs(2p − 1))²` white, limited to 1 |
| `blur_dissolve` | Blur dissolve | dissolve; both clips get the effect `blur` with `amount = round(60·(1 − abs(2p − 1)))` |
| `glitch_cut` | Glitch | a hard cut at p = 0.5; the clip shown gets the effect `glitch` with `amount = round(100·(1 − abs(2p − 1)))` |

Without a curve in the table it is linear. The two that use effects add theirs after the clip's own.

### 4.2 Document, playback and operation

- `TransitionType` gets the 17 names. `TransitionIn` gets optional `angle_degrees` (0..360), `color` (`#RRGGBB`), `easing` (`Easing` without `hold`), absent at the usual value of the type. New `src/document/transition_kinds.hpp/.cpp`: `struct TransitionKind { type, label, about, code, angles (none, any, quarter), usual angle, has_color, usual easing }`, `transition_kinds()`, `kind_of`, `normal`. The four present types are in the table too; the invariants and the window read it.
- `active_transition` stays: length and conditions don't depend on the type. `ActiveTransition` holds a pointer to the whole `TransitionIn` instead of the type.
- `scene.*`: new layer

```cpp
struct TransitionLayer {
  VideoLayer before, after;      // with their own place, opacity, look and effects
  int code = 0;
  double progress = 0;           // after the curve
  double angle = 0;              // degrees
};
```

  made where `scene.cpp` adds the two layers of a dissolve. `first_frame`: like a dissolve for all but the dips and `glitch_cut`. `blur_dissolve` and `glitch_cut` give ordinary layers with one more effect.
- `value_at` of keyframes knows the curves; use the same function for `p`.
- **`set_transition`** gets the new types and `angle_degrees`, `color`, `easing`. Rules: `setting_not_available` (as in plan 21) for one the type doesn't have; `value_out_of_range` for an angle that isn't a quarter where it must be. The three params left out get the usual values. The description lists the types in one line each, from the table; at most 500 tokens more.
- Audio tracks still only have `crossfade`.

### 4.3 Drawing

- `PreviewFrame::layers` gets `TransitionPicture { LayerPicture before, after; int code; double progress, angle; }`. **Both places fill it:** `Preview::current` (`preview.cpp`) and the loop in `export_video.cpp`. In both, the two clips must be in the list of clips in use, or their decoders are closed; `Preview::prepare_upcoming` must open the next clip early enough for a transition too. `Preview::current` doesn't stop at a transition as if it covered everything.
- `FrameDrawer::prepare`: draw each picture into a work picture, exactly as plan 21 does for a clip with effects, but **with its opacity**; then its effects; then a new image draw with two textures and `transition.frag`, over the whole canvas in the main pass, blended as usual. The work pictures stay taken until the next frame. No other pass is needed.
- New `transition.frag` with `effect.vert`: block with `correction`, canvas size, progress, angle as a vector, code; bindings `before` and `after`. One `switch` for the 14 kinds that need it. Colours are mixed multiplied by opacity; `film_dissolve` and `flash` divide first.
- Until both pictures are there, `complete` is false, as with a dissolve.

### 4.4 Part 1: window, agent, tests

- **Window:** the list of types in `ClipProperties.qml` is written out; make it a menu from `transition_kinds()` in three groups (Fades, Wipes, Movements), then length, angle (slider, or four arrows), colour and curve as far as the type has them. `EditorSession::changeTransition` takes a map.
- **Agent** (`system_v4.md`): "Use one kind in the whole video unless asked otherwise. Dissolve for calm, push or whip for energy (300 to 400 ms), dip_to_color for a new chapter." Evaluation, next free number: "Put a whip pan between all clips" passes if every cut of Main has `whip` and nothing else changed.
- **`tests/drawing_test.cpp`,** 64 × 64, grey (128) to red (204, 51, 51), directly with a `TransitionPicture`, ±3:

| Case | Expected |
|---|---|
| every kind at p = 0 and 1 | grey; red (the whole canvas) |
| `wipe` 0°, 0.5 | (10, 32) red, (54, 32) grey |
| `wipe` 90°, 0.5 | (32, 10) red, (32, 54) grey |
| `clock_wipe`, 0.25 | (48, 16) red, (16, 32) grey |
| `iris`, 0.5 | the middle red, corners grey |
| `barn_doors` 0°, 0.5 | (32, 32) red, (4, 32) grey |
| `push` 180°, 0.5 | (10, 32) grey, (54, 32) red |
| `slide` 0°, 0.5 | (10, 32) red, (54, 32) grey |
| `film_dissolve`, 0.5 | 172, 100, 100 (a dissolve gives 166, 90, 90) |
| `flash`, 0.5 | white |
| two small pictures (scale 50) with `wipe` | black outside both; the clip below shows through |

  Then playback tests (which layer at which frame, the curve, a dip in colour), cases for `set_transition`, an export frame against the preview for `push`, and old projects unchanged.
- **Measure** `--measure-cuts 12 --seconds 25` with `--dissolve` and once with `whip` on the 4K60 clip: at most 1 % of the pictures dropped. Two decoders at once is the known limit from plan 10; if only `whip` fails, take 9 samples.

### 4.5 Part 2: the points

```cpp
struct TimePoint { Ms at_ms = 0; Ms source_ms = 0; };   // at_ms from the clip's start
struct Retime {
  SpeedPercent speed_percent = SpeedPercent(100);
  Ms duration_ms = 0;
  /// Speed that changes, or time that doesn't run forwards. Then `speed_percent` is 100 and means nothing.
  … points;   // optional<vector<TimePoint>>
};
```

Rules, checked by `validate_document`: 2 to 400 points; the first `at_ms` is 0, the last is `duration_ms`; `at_ms` strictly increasing; the least and greatest `source_ms` are the clip's `source_in_ms` and `source_out_ms`, which must differ by at least 1 ms (a pure freeze takes 1 ms of source); not on audio tracks and not with stills.

`kSchemaVersion` stays 2: the parser accepts exactly one version, so raising it would need a conversion of every present project. The price: an older version of the app ignores `points` and plays the clip at normal speed, with a wrong end.

**`src/document/properties.*`** is the only place that knows them:

| Function | With points |
|---|---|
| `has_time_map(clip)` | new |
| `source_at(clip, t)` | straight line between the points around `t`, rounded |
| `timeline_at(clip, s)` | the first moment at which the line reaches `s`; if none, the clip's nearest edge |
| `piece(clip, from, to)` | points inside, one interpolated at each edge, `at_ms` counted from the new start; source range from the least and greatest; if they are equal, one end is moved by 1 ms within the file |
| `set_speed` | removes the points |
| `set_source_range` | not for such clips; callers check first |
| `is_silent` | true |

`mark_split`, fades and transitions need nothing. Keyframes stay tied to source times: a zoom on a moment happens each time the moment is seen.

**Operations that change source ranges** refuse such clips with the new rule `time_map_fixed` where they would have to invent source: `trim_clip` (it can shorten: a new in or out inside the range is turned into timeline times with `timeline_at` and cut with `piece`; only with points that run forwards), and, if plan 22 is built, `roll_slip_slide` when a clip would get longer, `slip`, `join_clips`, `replace_clip`. Message: "this clip has a changing speed; set it to normal first (retime_clip, mode normal)".

### 4.6 `retime_clip`

New operation: `clip_id`, `mode`, further params by mode, `ripple` (default true, as with `speed_percent` in `set_clip_properties`; use the same code for moving later clips).

| Mode | Params | Result |
|---|---|---|
| `ramp` | `points`: 2 to 20 of `{at_ms, speed_percent}` | the speed is reached at these moments and changes evenly between them |
| `reverse` | – | the points mirrored in time |
| `freeze` | `at_ms`, `hold_ms` | the picture at `at_ms` stands still for `hold_ms`, then the clip goes on |
| `boomerang` | – | once forwards, then backwards |
| `loop` | `times` 2..20 | the clip that many times |
| `fit` | `duration_ms` | one constant speed, so that it lasts that long |
| `normal` | – | the source range at 100 %, no points |

- `at_ms` is a timeline time **as the clip is now**. It names a moment of the picture; the result may show it earlier or later.
- **Ramp:** `at_ms` strictly increasing, within the clip. Between two moments with source times `s0`, `s1` and speeds `a`, `b` (as factors): it lasts `T = 2·(s1 − s0) / (a + b)`; at `t` the source is `s0 + a·t + (b − a)·t²/(2T)`. If `a ≠ b`, 16 equal steps of `t` become points; otherwise one line. Before the first moment the first speed holds, after the last one the last. Only on clips without points or that run forwards.
- **Reverse:** new `at_ms = D − at_ms`, in the opposite order. Twice gives the clip as it was; if the result is the plain source range at 100 %, `retime` is removed.
- **Freeze:** `source_ms` at `at_ms` twice, `hold_ms` apart; what follows moves by `hold_ms`.
- **Boomerang:** the points, then the mirrored ones without the first. **Loop:** between two rounds, the jump back takes 1 ms.
- **Fit:** `speed_percent = round(100 · source length / duration_ms)`; outside 10 to 1600: `speed_not_possible` (new), with the possible lengths in the message. The clip's `duration_ms` is exactly the one asked for, if the rule for constant speed allows it, else the nearest.

Other rules: `params_invalid` for params that don't belong to the mode; `outside_clip`; `property_not_applicable` on audio tracks; `too_many_points` over 400; `overlap` or `ripple_blocked` as for a new speed; `nothing_to_change` for `normal` on a normal clip. Every speed must be 10 to 1600.

### 4.7 Playing and exporting

- `source_ms_at` and `source_frame` (`scene.cpp`) use the points, in whole numbers: the source time at the frame's time, then the nearest frame of the file. Before and after the clip (in transitions) the first and last line go on, limited to the file.
- `VideoLayer` gets `bool backwards`: the line at this frame goes down.
- **Forwards with changing speed:** `want(us, ahead_us)` as now, with `ahead_us` times the speed at this moment.
- **Backwards** is the difficult part, because video can only be decoded forwards. `VideoSource::want_before(us, behind_us)`: decodes from the last key frame before `us − behind_us` up to `us` and keeps the pictures of that range; it begins on the range before that when half are used. For clips with points, `Preview` allows 40 pictures instead of `pictures_for`.
- Export uses the same and waits for each exact picture. It is slower; that is accepted.
- **Before building the operation, measure it** with a test program in `src/engine/playback_test`: the 1080p60 and 4K60 clips backwards. Bar: 1080p60 drops at most 1 %; at 4K the preview may show the nearest picture and be marked as behind, as it is today when it can't keep up. If 1080p fails too, stop: reversed clips then need a file made for it (plan 29).

`map_to_timeline`: clips with points give no words or silences; a shot's range is from the smaller to the larger of its two timeline times.

### 4.8 Window and agent

- `ClipProperties.qml`, under the speed: a button "Change over time" with a menu: Speed up, Slow down, Slow in the middle (ramps with 3 points: 100 → 300, 100 → 40, 100 → 40 → 100 over the whole clip), Backwards, Forwards and back, Repeat, Freeze here (at the playhead, 1 s), Normal. Instead of the speed slider such a clip shows "Changing speed" and "Normal". A small graph of the speed: 60 px high, the points as lines, not editable.
- `ClipBlock.qml`: a sign for a clip that runs backwards or whose speed changes (icons `rewind`, `activity` from lucide).
- `properties_view.cpp`: `time: {"kind": "ramp" | "reversed" | "custom", "speeds": [{at_ms, speed_percent}]}` with at most 10 speeds, never the points.
- **Prompt:** speeds with `retime_clip`; "slow down at the moment X" is a ramp with four points (100, 40, 40, 100) around it, about 300 ms apart; ramps to a song: the fast parts end on the beats from the beat tools; such clips are silent. Evaluations, next free numbers: "Play the second clip backwards" (its points run from the out to the in point, the project is as long as before), "Freeze the last picture for 2 seconds" (the project is 2000 ms longer, the last 2000 ms show one source time).

### 4.9 Part 2: tests

Clip 0-1000, source 0-1000 unless noted:

| Call | Expected |
|---|---|
| ramp 100 at 0, 300 at 1000 | lasts 500; source at 250 is 375 |
| ramp 100, 300 at 0 and 500 | the first half lasts 250, the rest 167 (500 / 3) |
| reverse | points (0, 1000), (1000, 0); `source_at` 200 = 800; `timeline_at` 800 = 200 |
| reverse twice | the clip as before, no `retime` |
| freeze at 400 for 500 | points (0, 0), (400, 400), (900, 400), (1500, 1000) |
| boomerang | lasts 2000; source at 1500 is 500 |
| loop 2 | lasts 2001; source at 1501 is 500 |
| fit 400 | speed 250, lasts 400 |
| split the frozen clip at 600 | points (0, 0), (400, 400), (600, 400) and (0, 400), (300, 400), (900, 1000) |

Also: later clips follow with `ripple`; a keyframe inside a reversed clip; a dissolve into a reversed clip goes on past its end; every rule; project file and schema snapshot (only `points` new). **`tests/preview_test.cpp`** with `footage.mkv`: each frame of a reversed clip is the exact one; the same in an export. **By hand:** a ramp on real footage, backwards at 1080p and 4K, freeze at a cut.

### 4.10 Documents

`plans/results/27-transitions-and-time.md`, one part each; `DECISIONS.md` ("Changing speed is a list of points", "Transitions get both pictures"), next free numbers; AGENTS.md of the changed folders; the catalog's "Now" column and stage table; the table of parts above; [README.md](README.md). When both parts are built, this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Plan 21 is built differently from its text | Read its result and `effect_chain.hpp` before part 1; adapt §4.3 first |
| Playing backwards is too slow | Measured before anything else is built on it (§4.7) |
| A place still calculates with `speed_percent` on its own | `grep -rn "speed_percent\|retime" src`: everything outside `properties.*` that calculates must go through it |
| 17 transitions tempt the model to use a different one at each cut | The sentence in the prompt |

## 6. Proposals to confirm

1. **Clips with a changing speed are silent.**
2. **A transition stays centred on the cut.**
3. **These 17 transitions,** and one length for all as now (500 ms).
4. **Part 1 before part 2.**
