# 27: More transitions, and speed that changes

Stage G of the [editing catalog](editing-catalog.md#stages).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | passed |
| reviewed_revision | git blob `0601ca87b312b9401c2bc4613f5b0d35d0d16192` (last look of round 4: part 2; after it only this block and the table of parts changed); part 1 retains round 2 evidence |
| review_evidence | [Round 1](critiques/27-transitions-and-time-goldfish-round-1.md), 2027-01-01: both parts need changes. All findings are worked in. [Round 2](critiques/27-transitions-and-time-goldfish-round-2.md), 2027-01-01: part 1 passed, part 2 needs changes. All findings are worked in, and the sound of clips with a changing speed is new (§4.7a). [Round 3](critiques/27-transitions-and-time-goldfish-round-3.md), 2027-01-01: part 2 needs changes. All five findings are worked in. [Round 4](critiques/27-transitions-and-time-goldfish-round-4.md), 2027-01-01: changes needed, all local. All are worked in. Its follow-up check, same day, on `33e341e8`: 2a to 2d and 2f can start; 2e after one change to rule 5 of §4.7a. Its last look on `0601ca87`: part 2 passed. |
| blocked_by | none |
| next_action | Listen to the sound of part 2, and join it with plan 25 after the merge (see the end of this file) |

| Part | Content | Status | Goldfish |
|---|---|---|---|
| 1 | Seventeen transitions (§4.1 to §4.4) | built ([results](results/27-transitions-and-time.md)) | passed (round 2; its three minor points are worked in) |
| 2 | Speed ramps, reverse, freeze, loops (§4.5 to §4.9) | built, nobody has listened yet ([results](results/27-transitions-and-time.md#part-2-speed-and-time-2027-01-02)) | passed (round 4 and its follow-up) |

The parts don't depend on each other. Each is reviewed, built and committed on its own. Steps:

| Step | Content |
|---|---|
| 1a | Table, document, playback, operation (§4.1, §4.2) |
| 1b | Drawing, preview, export (§4.3) |
| 1c | Window, agent, evaluation, measurement (§4.4) |
| 2a | Points in the document, and every place that reads a speed (§4.5) |
| 2b | `want_before` with its rule for the store, and measuring it (§4.7). If it fails, stop and ask. |
| 2c | `retime_clip`, trimming, keyframes (§4.5, §4.6) |
| 2d | Playing and exporting (§4.7) |
| 2e | Sound (§4.7a) |
| 2f | Window and agent (§4.8) |

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/document`, `src/operations`, `src/playback`, `src/engine`, `src/export`, `src/footage`, `src/timeline`, `src/agent`, `src/app`, `tests` and `tests/cases`; for part 1 also [plan 21](completed/21-effect-list.md) §4.3. All paths are from the repo root.

## 1. Problem

There are three transitions for pictures: dissolve, dip to black and dip to white. They only change opacity; a transition that moves or cuts the pictures isn't possible. And a clip has one speed from start to end, always forwards.

**Done when**

- the 17 transitions of §4.1 work in the window, for the agent and in the export (TRN-4, 7, 8, 9, 10 with a noise picture, 11, 12, 13, 14 spin only, 16, 17 flash only; TRN-6 the curve);
- a clip can, with its sound, speed up and slow down smoothly, run backwards, stop at a picture, go on repeating or go forwards and back (TIM-3, 4, 5, 6, 7 in part, 11; CUT-13).

**Not included:** where a transition lies (it stays centred on the cut), warp and liquid (TRN-15), light leaks from pictures, 3D (TRN-18), masked reveals and stingers from files (TRN-19, 20), transitions on texts (TRN-23), favourites (TRN-25), repeated jump cuts (TIM-8), blended and made-up frames (TIM-9, 10: [plan 29](29-files-from-originals.md)).

## 2. Technical plan

1. **A transition gets both pictures.** The outgoing and the incoming clip are each drawn into a work picture of plan 21; a new shader mixes the two. The three present transitions stay as they are, because they are right and cheap.
2. **One table of kinds,** like that of the effects. A new transition is a row and a case in the shader.
3. **Transitions that only change each picture** (blur, glitch) use the effects of plan 21 and need no shader code.
4. **A changing speed is a list of points** in `Retime`: at this moment of the clip, this source time; straight lines between. Ramps, reverse, freeze and loops are all such lists. One operation works them out, so neither the model nor the window calculates (D-034).
5. **The sound follows the same points,** with its pitch kept, also backwards. A small stretcher of our own takes short pieces from where the points say, so sound and picture can't drift apart.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| FFmpeg's `xfade` | It runs on the processor, in the export only |
| Each transition as keyframes on place and effects | Many keyframes per cut, which later cuts would break |
| Speeds with curves in the document instead of points | Every question ("which source time is now?") would need integrals, in many places. Lines need one multiplication. |
| Speed as a keyframed property | A clip's length would depend on its animation, and cutting it would change it |
| A freeze as a new picture file | A file for every freeze, and it couldn't be undone |
| `atempo` for the sound, its tempo changed at each point | Tried on 2027-01-01: with 16 steps from 100 to 300 % sounds came up to 195 ms early, from 100 to 50 % up to 200 ms. It only counts lengths, and the mistakes add up. |
| Sound that changes its pitch with the speed, like a tape | Simpler, but a clip at a constant speed keeps its pitch (plan 25) |
| Clips with a changing speed are silent | The user wants to hear them (§6) |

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
| `noise_wipe` | Cloudy | – | value noise `n` with 6, 12 and 24 cells across the width, weights 4:2:1 (sum 1), then `clamp((n − 0.25) / 0.5, 0, 1)`; `s = 0.15`; whole-number hash as in plan 21, between the grid points with `ss` |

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
| `film_dissolve` | Film dissolve | mixed in linear light: with the colours divided by their opacities `aA`, `aB` and `a = mix(aA, aB, p)`: `(((1 − p)·aA·A^2.4 + p·aB·B^2.4) / a)^(1/2.4)`, opacity `a`. So where only one picture is, it fades as in a dissolve |
| `flash` | Flash (the usual one for "a flash"; `dip_to_white` is the slow, quiet one) | `mix(A, B, ss(0.45, 0.55, p))`, plus `(1 − abs(2p − 1))²` white, limited to 1 |
| `blur_dissolve` | Blur dissolve | dissolve; both clips get the effect `blur` with `amount = round(60·(1 − abs(2p − 1)))` |
| `glitch_cut` | Glitch | a hard cut at p = 0.5; the clip shown gets the effect `glitch` with `amount = round(100·(1 − abs(2p − 1)))` |

Without a curve in the table it is linear. The two that use effects add theirs after the clip's own.

### 4.2 Document, playback and operation

- `TransitionType` gets the 17 names. `TransitionIn` gets optional `angle_degrees` (0..360), `color` (`#RRGGBB`), `easing` (`Easing` without `hold`), absent at the usual value of the type. New `src/document/transition_kinds.hpp/.cpp`: `struct TransitionKind { type, label, group, about, code, angles (none, any, quarter), usual angle, has_color, usual easing }`, `transition_kinds()`, `kind_of`, `normal`. `group` is `fade` (the present three, and everything under "Light and colour"), `wipe` or `movement`. The four present types are in the table too; `dissolve` and the dips get `easing` as well, `crossfade` has no settings, because the sound doesn't read them; the invariants and the window read it.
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
- `value_at` of keyframes knows the curves; use the same function for `p`. With a curve the middle of a dip isn't at half of its frames; `first_frame` may then open the next clip a little early or late, which is accepted.
- **`set_transition`** gets the new types and `angle_degrees`, `color`, `easing`. Rules: `setting_not_available` (as in plan 21) for one the type doesn't have; `value_out_of_range` for an angle that isn't a quarter where it must be. The three params left out get the usual values. The description lists the types in one line each, from the table; at most 500 tokens more.
- Audio tracks still only have `crossfade`.
- **Other places that list types or settings:**

  | Place | What happens if it is forgotten |
  |---|---|
  | `describe_transition` (`src/operations/describe.cpp`) | an unknown type reads "Removed the transition of …". Take the names from `transition_kinds()`. |
  | `properties_view.cpp` | the agent sees only type and length, and resets angle, colour and curve without knowing |
  | `properties_of` in `editor_session.cpp` | the window doesn't get them |
  | `evals/support/document.py` | every evaluation with a new type fails on reading |
  | the message of `setting_not_available` in `describe.cpp` | says "This effect …" |
  | `solid_part` (`frame_drawer.mm`) and tests with `SolidLayer{.white = …}` | know only black and white |

### 4.3 Drawing

- `PreviewFrame::layers` gets `TransitionPicture { std::optional<LayerPicture> before, after; int code; double progress, angle; }`. **Both places fill it:** `Preview::current` (`preview.cpp`) and the loop in `export_video.cpp`. In both, the two clips must be in the list of clips in use, or their decoders are closed; `Preview::prepare_upcoming` must open the next clip early enough for a transition too. `Preview::current` doesn't stop at a transition as if it covered everything.
- `FrameDrawer::prepare`: draw each picture into a work picture and apply its effects, exactly as plan 21 does, **with opacity 1**; then a new image draw with two textures and `transition.frag`, which multiplies each picture with its clip's opacity first. (Opacity before the effects would change `glow`: the clip would jump in brightness when the transition begins and ends.) It draws over the whole canvas in the main pass, blended as usual. The work pictures stay taken until the next frame. No other pass is needed.
- New `transition.frag` and `transition.vert` (pipelines load two files of one name, and `effect.vert` declares the block of the effects); add both to the list of shaders in `CMakeLists.txt`. Block with `correction`, canvas size, progress, angle as a vector, code, both opacities; bindings `before` and `after`. One `switch` for the 14 kinds that need it. Colours are mixed multiplied by opacity; `film_dissolve` and `flash` divide first.
- Until both pictures are there, `complete` is false, as with a dissolve. **A picture whose file is missing or can't be opened** is absent, counts as transparent and doesn't make the frame incomplete; its error is noted as today. Otherwise the preview would stay on an old frame.

### 4.4 Part 1: window, agent, tests

- **Window:** the list of types in `ClipProperties.qml` is written out; make it a menu from `transition_kinds()` in its three groups (Fades, Wipes, Movements), then length, angle (slider, or four arrows), colour and curve as far as the type has them. `EditorSession::changeTransition` takes a map. Settings that are left out get their usual values, so a change of length, angle, colour or curve sends all present settings of the type, and a change of the type sends only the type and the length.
- **Agent** (`system_v4.md`): "Use one kind in the whole video unless asked otherwise. Dissolve for calm, push or whip for energy (300 to 400 ms), dip_to_color for a new chapter." The line "A flash is one dip_to_white with 200 to 300 ms" becomes "one `flash`"; `check_flash` in `evals/eval_footage.py` accepts both types. Evaluation, next free number: "Put a whip pan between all clips" passes if every cut of Main has `whip` and nothing else changed.
- **`tests/drawing_test.cpp`,** 64 × 64, grey (128) to red (204, 51, 51), directly with a `TransitionPicture`, ±3. Only the 14 kinds with shader code; `dip_to_color`, `blur_dissolve` and `glitch_cut` are tested as layers of the scene:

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
| a clip at opacity 50 with `glow`, `wipe` at p = 0 | the same as without a transition |
| `before` absent, `wipe` 0°, 0.5 | (10, 32) red, (54, 32) the background |
| two small pictures (scale 50) with `wipe`, nothing below | black outside both |
| the same over a clip on the track below | that clip outside both |

  Then playback tests (which layer at which frame, the curve, a dip in colour), cases for `set_transition`, an export frame against the preview for `push`, and old projects unchanged.
- **Measure** `--measure-cuts 12 --seconds 25` with `--dissolve` and once with `whip` on the 4K60 clip (`--dissolve` is a yes or no today; make it `--transition <type>`): at most 1 % of the pictures dropped. Two decoders at once is the known limit from plan 10; if only `whip` fails, take 9 samples.

### 4.5 Part 2: the points

```cpp
struct TimePoint {
  Ms at_ms = 0;       // from the clip's start
  Ms source_ms = 0;
  … jump;             // optional<bool>, absent if false: from here to the next point a loop starts again
};
struct Retime {
  SpeedPercent speed_percent = SpeedPercent(100);
  Ms duration_ms = 0;
  /// Speed that changes, or time that doesn't run forwards. Then `speed_percent` only remembers the
  /// speed of a clip that was turned around as a whole; otherwise it is 100.
  … points;   // optional<vector<TimePoint>>
};
```

Rules, checked by `validate_document`: 2 to 400 points; the first `at_ms` is 0, the last is `duration_ms`; `at_ms` strictly increasing; the least and greatest `source_ms` are the clip's `source_in_ms` and `source_out_ms`, which must differ by at least 1 ms. If all points have the same source time (a pure freeze), that time only has to lie within the range, which is then 1 ms long. `jump` is never on the last point, and the line after it lasts exactly 1 ms. `speed_percent` other than 100 only with exactly two points that go down, and then with the same tolerance for the length as today (`check_properties`). Not on audio tracks; whichever of this plan and plan 24 is built second adds "not with stills". The rule "stores the usual speed" in `check_properties` doesn't count for a `retime` with points.

`kSchemaVersion` stays 2: the parser accepts exactly one version, so raising it would need a conversion of every present project. The price: an older version of the app ignores `points`, plays the clip at normal speed with a wrong end, and refuses every edit of the project, because it finds a stored speed of 100.

**`src/document/properties.*`** is the only place that knows them:

| Function | With points |
|---|---|
| `has_time_map(clip)` | new |
| `plain(clip)` | new, used by `piece` and every mode of `retime_clip`: first leaves out points that lie exactly on the line between their neighbours. A jump is never merged. If one line forwards or backwards remains, its speed `v` is the `speed_percent` the clip had before, if that isn't 100 and fits within the tolerance of `check_properties`; otherwise its speed rounded to whole percents, from 10 to 1600, if `timeline_length(range, v)` is **exactly** the clip's length; otherwise there is none. Only `reverse` and `piece` hand over the speed from before; the other modes hand over 100, so `fit` stays exact. With a `v`: forwards it is stored as `speed_percent` `v` without points, or without `retime` at 100; backwards `v` stands next to the points. Without: the points stay, `speed_percent` is 100. The remembered speed is needed because several speeds have the same rounded length: 1000 ms last 63 ms at 1600 and at 1587 % |
| `is_jump(line)` | new: the point where it begins has `jump`. Never worked out from the numbers: a short slow round jumps back by only 10 ms, and a clip at 1600 % can have 1601 % because lengths are rounded |
| `direction(clip)` | new: `forwards` (every line goes up; also without points), `backwards` (every line goes down), `mixed` (everything else: freezes, forwards and back, and everything with a jump) |
| `timeline_range(clip, from, to)` | new: where a part of a source range is seen first. Jumps are skipped. The range counts without its end, unless that is the clip's `source_out_ms`, and a line that only touches it in one point doesn't count. The first line that is left, and from there on as long as the lines stay in it; a jump ends it; smaller time first. Two calls of `timeline_at` aren't enough: with (0, 600), (400, 1000), (1400, 0) the range 500-700 is seen at 0-100, not 100-900 |
| `source_at(clip, t)` | straight line between the points around `t`, rounded |
| `timeline_at(clip, s)` | the first moment at which a line that isn't a jump reaches `s`; if none, the clip's nearest edge |
| `piece(clip, from, to)` | points inside, one interpolated at each edge, `at_ms` counted from the new start; source range from the least and greatest; **a jump at an edge is left out:** the point on its other side moves to the edge, without `jump`, so the length stays. Jumps inside keep their mark. If all points have the same source time, the range is made 1 ms long: the millisecond **before** that time if it was the clip's `source_out_ms`, otherwise the one after it. So a freeze can be cut inside, also twice. Its picture stays (§4.7), with one exception: cut in the middle of a clip, the part that now has the freeze at its `source_out_ms` (forwards the left one, backwards the right one) looks like a clip whose last picture was frozen, and shows the picture of the file before it. The two can't be told apart from the points, and for the second this is right. Accepted. At the end `plain`: a clip whose freeze was cut off is an ordinary clip again |
| `set_speed` | removes the points |
| `set_source_range` | not for such clips; callers check first |
| `is_silent` | muted, volume 0, or no line that is heard |
| `is_line_heard(clip, line)` | new: it moves, isn't a jump, and its speed is from 25 to 400 %, backwards too (the limits of plan 25). If `speed_percent` isn't 100, that is the speed. Otherwise times are rounded to ms, so a line of `d` ms over `q` ms of source is heard if `q − 1 ≤ 4·(d + 1)` and `4·(q + 1) ≥ d − 1`. Otherwise 1001 ms at 400 % (250 ms, so 400.4 %) would fall silent when it is turned around |
| `words_are_heard(clip)` | new: no line goes down, every line that moves is heard, and there is at least one. So also with a freeze, but not for a piece that only stands still. For a constant speed: 100 %, or `is_speed_heard` if plan 25 is built |

`mark_split`, fades and transitions need nothing. Keyframes stay tied to source times: a zoom on a moment happens each time the moment is seen.

**Trimming** works for every clip with points, also backwards and repeated ones (decided by the user, 2027-01-01). Source times don't name an edge there: a freeze has one source time, a loop shows each several times. So it goes by timeline time:

- `trim_clip` gets two optional params, `new_start_ms` and `new_end_ms`: timeline times within the clip as it is now. The clip keeps what lies between them, through `piece`, and **its start on the timeline stays where it is,** as the tool promises. They can't be given together with `source_in_ms` or `source_out_ms` (`params_invalid`). They work for all clips. Outside the clip: `outside_clip`, or `time_map_fixed` if it has points.
- `source_in_ms` and `source_out_ms` on a clip with points: `time_map_fixed`, whose message names the two new params.
- The clip can only get shorter. What was cut off is gone from its points, so it can't be pulled out again; undo brings it back.
- **The window:** `trim_to` (`src/timeline/drag.cpp`) calculates the source time from `speed_percent` itself; drags, `trim_to_playhead` and `extend_to_playhead` (`quick_edits.cpp`) all use it. For clips with points it sends `new_start_ms` or `new_end_ms` instead. An edge dragged outwards stops at the present one, and at least one frame is left, as `least` in `trim_to` does today. At the start without ripple the right edge stays: `trim_clip`, then `move_clip` to where the edge was dropped, as now.
- **The inspector's fields** "Source in" and "Source out" (`InspectorPanel.qml`) can't be edited for clips with points.
- `describe_operation` builds its sentence only from the source times and would say "Trimmed a clip ()"; with the new params: "Trimmed a clip (from 0:01.2 to 0:03.4)".
- The tools' definitions in `tests/fixtures/tools.json` and `agent_tools.json` get the two params by hand.

**Other operations that change source ranges** refuse clips with points with the new rule `time_map_fixed`: `slip`, `join_clips`, `replace_clip`, and `roll_slip_slide` where such a clip would get longer. If it gets shorter, `move_start` and `move_end` (`roll_slip_slide.cpp`) use `piece` instead of `resize`, and the limit is its present length. Message: "this clip has a changing speed; set it to normal first (retime_clip, mode normal)". For a pure freeze, which has nothing to go back to: "this clip is a still picture; only its length can be made shorter".

**Keyframes** (decided by the user, 2027-01-01: possible on clips that run backwards). They are stored at source times in rising order, and a keyframe's curve leads to the next one *in the source*. On a clip that runs backwards that is the one before it in time. By `direction`:

- **`forwards`:** as today.
- **`backwards`:** `set_keyframes` takes timeline times in rising order as always and stores them in the opposite order. The curve from a keyframe to the next one in time is stored with that next one, mirrored: `ease_in` and `ease_out` change places, `linear` and `ease_in_out` stay. The keyframe that is first in time then stands last in the source; its stored curve means nothing and is `linear`.
  - Two helpers in `src/document/animation.*`, `in_time_order` and `in_source_order`, turn a list around in both directions. `set_keyframes` with mode `add` turns the present list around, adds, and turns it back. `add_animations` in `properties_view.cpp` uses the first, or the agent would see none (it compares with the source times of start and end, which are the wrong way round here). `EditorSession::setKeyframe` takes the curve of a present keyframe from it.
  - **Every stretch between two keyframes has one curve, and both helpers keep it with its stretch,** also `hold`. In the source a `hold` keeps the earlier value and jumps at the end. Played backwards it jumps at once to the next keyframe's value and stays there. `in_time_order` therefore shows `hold` on the keyframe with which the stretch begins *in time*, like every other curve, only not mirrored; `in_source_order` puts it back. So turning a list around twice changes nothing but the curve of the last keyframe, which belongs to no stretch and becomes `linear`.
  - **A new `hold` is refused,** because on such a clip it wouldn't hold: `easing_not_possible` (new), "hold doesn't work on a clip that runs backwards; use two keyframes one frame apart". Accepted is a `hold` on a keyframe from which a stretch with `hold` starts already: then it is one that the view or the window sends back. Other curves that can't be mirrored (plan 28: `overshoot`, `bounce`) have the same two rules.
  - A new keyframe inside a stretch divides it: the first part (in time) keeps the curve of the stretch, the second gets the one that was given.
- **`mixed`:** `keyframes_need_one_direction` (new); removing them is allowed. The window's diamonds are off and say why. The view shows `"keyframes": "follow the source"` with the names of the properties.
- **`copy_properties`** writes keyframes straight into its targets, also for "Paste properties". If the source clip has an animation that is copied, both clips must have the same `direction`, and not `mixed`: otherwise `keyframes_need_one_direction`, nothing is changed. Between two forwards as today. Between two backwards the keyframes move by the difference of the two `source_out_ms`, because there a clip begins at its out point.
- **Turning a clip around** (`reverse`) leaves stored keyframes as they are: they belong to the picture, so a zoom plays backwards with it. A stored `hold` stays and also plays backwards.

**Places that take a speed of 100 for "normal":** with points `speed_percent` is mostly 100 and never enough to know the speed, so these need `has_time_map` too:

| Place | Otherwise |
|---|---|
| `goes_on` (`src/footage/edit_issues.cpp`) | a ramp and the normal clip after it count as one, and cut words aren't noticed |
| `badge` (`src/app/editor/models.cpp`) | no sign of the speed |
| the readable timeline (`src/document/notation.cpp`) | a ramp looks like an ordinary clip; write the kind of §4.8 instead of the speed |
| `EditorSession::levels_of` (the waveform) | **reads outside its memory:** it takes the source times at both edges of a bar and needs the second to be the later one. Backwards and over a jump it isn't. Take the smaller and the larger of the two windows. The `grep` of §5 doesn't find this place |
| `check_properties` (`src/document/invariants.cpp`) | refuses every list of points; its tolerance only counts with points if a speed is remembered |
| `map_to_timeline`, `speech_on` | use `words_are_heard` |
| `find_cut_words` and the check of fades in `edit_issues.cpp` | they skip silent clips, which these no longer are, and would calculate with a plain offset: skip clips with points |
| `mix_loudness` ([plan 25](25-sound.md), if built) | takes the source time from `source_at` |

### 4.6 `retime_clip`

New operation: `clip_id`, `mode`, further params by mode, `ripple` (default true, as with `speed_percent` in `set_clip_properties`; use the same code for moving later clips).

| Mode | Params | Result |
|---|---|---|
| `ramp` | `points`: 2 to 20 of `{at_ms, speed_percent}` | the speed is reached at these moments and changes evenly between them |
| `reverse` | – | the points mirrored in time |
| `freeze` | `at_ms`, `hold_ms` | the picture at `at_ms` stands still for `hold_ms`, then the clip goes on |
| `boomerang` | – | once forwards, then backwards |
| `loop` | `times` 2..20 | the clip that many times |
| `fit` | `duration_ms` | one constant speed, so that it lasts **exactly** that long |
| `normal` | – | the source range at 100 %, no points |

- `at_ms` is a timeline time **as the clip is now**. It names a moment of the picture; the result may show it earlier or later.
- **Ramp:** `at_ms` strictly increasing, within the clip. Between two moments with source times `s0`, `s1` and speeds `a`, `b` (as factors): it lasts `T = 2·(s1 − s0) / (a + b)`; at `t` the source is `s0 + a·t + (b − a)·t²/(2T)`. If `a ≠ b`, equal steps of `t` become points: 16, or as many as fit at 1 ms or more; points that round to the same ms, or to the same source time, as the one before are left out (the last point always stays, then the one before it goes). Otherwise one line. Before the first moment the first speed holds, after the last one the last. Only if `direction` is `forwards` (otherwise `time_map_fixed`), and a part that stands still doesn't count as that.
- **Reverse:** new `at_ms = D − at_ms`, in the opposite order. `jump` moves to the other end of its line. Every mode ends with `plain` (§4.5), and `reverse` gives it the clip's speed from before. So turning a clip with a constant speed around twice gives exactly the clip as it was.
- **Freeze:** `source_ms` at `at_ms` twice, `hold_ms` apart; what follows moves by `hold_ms`. `at_ms` may also be the clip's start or end ("freeze the last picture"). `hold_ms`: one frame to 600 000.
- **Boomerang:** the points, then the mirrored ones without the first. **Loop:** between two rounds, the jump back takes 1 ms and its first point gets `jump`. Nothing is shown of this millisecond (§4.7).
- **Fit:** the points (0, in), (`duration_ms`, out), then `plain`. So it is stored as a whole percent where that gives exactly this length, and as points otherwise: 60 000 ms in 41 000 would last 41 096 at 146 %. Both are heard (the whole percent once plan 25 is built). A speed outside 10 to 1600: `speed_not_possible` (new), with the possible lengths in the message. What ran backwards or changed before is gone.
- **`set_speed`, `fit` and `normal` make a clip run forwards again.** So "backwards at half speed" is first the speed, then `reverse`; the description of the tool says so.

Other rules: `params_invalid` for params that don't belong to the mode; `outside_clip`; `property_not_applicable` on audio tracks; `too_many_points` over 400; `overlap` or `ripple_blocked` as for a new speed; `nothing_to_change` for `normal` on a normal clip. Every speed must be 10 to 1600. A result under one frame: `too_short`.

### 4.7 Playing and exporting

- `source_ms_at` and `source_frame` (`scene.cpp`) use the points, in whole numbers: the source time at the frame's exact time, then a frame of the file:

  - Time counts from the clip's first frame on, as now (`source_frame`), not from its start in ms.
  - `n(t)` is the nearest frame of the file for a source time `t`. `first = n(source_in_ms)`, `last = max(first, n(source_out_ms) − 1)`.
  - **Line goes up:** `n`. **Line goes down:** `n − 1`. A range ends *before* its out point, so a clip 0-1000 at 60 fps has the frames 0 to 59, and backwards it shows 59, 58, … 0. With `n` it would be 60 to 1, and after a cut 60 is a picture of the next shot. **Line stands still:** `n`.
  - **Inside the clip the result is limited to `first` … `last`,** for every clip with points. Otherwise a 25 fps file in a project of 60 would end backwards on a picture of the shot before.
  - **All points at one source time** (a piece of a freeze): `n`, or `n − 1` if that time is `source_out_ms`; no other limit.
  - At a point, the line that begins there counts. A frame inside a jump (`is_jump`) shows the point where it ends.

  Before and after the clip (in transitions) the first and last line go on, limited to the file only. A line that stands still keeps the limit `first` … `last` there too, or a frozen last picture would change to one of the next shot in the middle of a dissolve.
- `VideoLayer` gets `bool backwards`: the line at this frame goes down and isn't a jump. And `int round`: the number of jumps before this frame.
- **Forwards with changing speed:** `want(us, ahead_us)` as now, with `ahead_us` times the speed at this moment. While the picture stands still that would be 0, and nothing would be ready afterwards: then the speed of the next line counts.
- **Backwards** is the difficult part, because video can only be decoded forwards. `VideoSource::want_before(us, behind_us)`: decodes from the last key frame before `us − behind_us` and keeps the pictures of that range; it begins on the range before that when half are used.
  - `behind_us` is half of what the store holds, in the preview and in the export.
  - **The store** gets a third rule in `PictureStore::trim`: pictures outside the wanted range go first, those before it while the decoder passes through them, then those after `us`.
  - **The seam:** a picture counts as exact only if the next one was decoded after it (`closest`). So decoding goes one picture beyond the end of its range, or the export would wait there for 30 s and fail.

  For clips with a line that goes down, `Preview` allows `max(pictures_for, 40)` pictures; for others as now. `SourcePool::get` reads that number only when it opens a file, so it must pass a new number on to an open one (a clip on the screen is turned around). 40 pictures of 4K are 500 MB at 8 bits and 1 GB at 10 bits for each such clip, and twice that for a loop that runs backwards (two decoders).
- **`Preview::prepare_upcoming`** uses `want_before` for a clip that begins backwards; otherwise it loads pictures that are never shown.
- **Loops:** the pool has one decoder per clip id, and the jump back would be a seek in the middle of playing. So the rounds take turns with two decoders: an even `VideoLayer.round` under the clip's id, an odd one under the id with `:again`. One function gives the key from the layer; `Preview::current`, `ExactPictures::get` and both lists of clips in use (`keep_only` in `export_video.cpp` gets only the clip's id today and would close the second decoder at every frame) use it. `next_jump(clip, t)` in `properties.*` says when the next round begins and at which source time; `prepare_upcoming` treats it like a clip that begins soon. Only the **next** round is prepared: the one after it belongs to the decoder that is playing. Both ids count as in use.
- Export uses the same (its store holds 16) and waits for each exact picture. It is slower; that is accepted.
- **Before building the operation, measure it** with a test program in `src/engine/playback_test`: 1080p60 and 4K60 backwards, with a store of 40 pictures (`Player` keeps 64), and a loop of 2 s. The distance between key frames decides the result: a step of 20 pictures needs about 40 decoded ones with a key frame every second, and about 135 with one every 250 pictures. So add two 1080p60 clips to `scripts/make_playback_clips.sh`, with a key frame every 60 and every 250 pictures, and measure both. Bar: 1080p60 with a key frame every second drops at most 1 %; write down the other; at 4K the preview may show the nearest picture and be marked as behind, as it is today when it can't keep up. If 1080p fails too, stop: reversed clips then need a file made for it (plan 29).

`map_to_timeline`: clips with points give words and silences if `words_are_heard`, converted with `timeline_at`; a shot's range is its `timeline_range`, and the shots of a clip are sorted by their start, because `split_at_shots` (`bulk_cuts.cpp`) expects them in order of time. `shown_parts` (`src/footage/search.cpp`) converts on its own today and uses `timeline_range` too.

### 4.7a Sound

Clips with points are heard (decided by the user, 2027-01-01): faster and slower with their pitch kept, backwards backwards. Clips with a constant whole percent go the way of [plan 25](25-sound.md) (`atempo`), or stay silent as long as that isn't built; this section doesn't depend on it.

New `src/engine/sound/line_stretch.hpp/.cpp`, without FFmpeg:

```cpp
/// In `playback/audio_plan.hpp`. `heard` comes from `is_line_heard`; a jump isn't in the list, its
/// millisecond belongs to the line after it, which then begins 1 ms earlier at the same source time.
struct SoundLine { Ms at_ms, end_ms, source_ms, source_end_ms; bool heard; };

/// Sound of a file along a clip's points, 48 kHz stereo. Quick in order, from any sample on.
class LineStretch {
 public:
  LineStretch(std::vector<SoundLine> lines, SoundSource source);   // SoundSource: see plan 25 §4.2, or make it here
  void read(std::int64_t from, float* out, std::int64_t frames);    // `from` counts from the clip's start
};
```

Overlapping pieces ("grains"), all numbers in samples:

1. A grain is 1920 long (40 ms), one every 960, grain `k` with its middle at output sample `960·k`, counted from the clip's start, from `k = 0` to the first one at or after the end. Each is multiplied by `0.5 − 0.5·cos(2π·i / 1920)`; two neighbours add up to 1.
2. Its middle in the source is where the line says at `960·k`, in decimals, rounded to a sample. For the last grain, whose middle can lie after the clip's end, the last line goes on. It is read forwards on a line that goes up, backwards on one that goes down.
3. **Fitting:** it may be moved by up to ±480 so that it continues the grain before it: compare its first half with the second half of the grain before, over both channels added. Take the largest `c/√(e₁·e₂ + 10⁻⁹) − 0.1·|d|/480`, with `c` the sum of products, `e₁`, `e₂` the sums of squares and `d` the move. The last part prefers small moves. The next grain starts from its own line again, so nothing adds up. Not moved: the first grain, one after a silent grain, after a change of direction, or if the grain before is silence.
4. **Silent grains:** the line there isn't heard: a freeze, under 25 or over 400 %. Because grains overlap, sound fades in and out within 20 ms at such places.
5. **Every sample of a grain that is heard within the clip comes from inside the source range,** the out point not included. So nothing that was cut away is heard, and no grain breaks off in the middle of a sound, which would click: at a jump, at a turn, at the first sample of a clip that runs backwards, and before the end of a slow clip. A grain for which this isn't so is moved as far as needed, also by more than 480, and is fitted only among the places where it is so. What lies before the clip's start or after its end on the timeline isn't heard and doesn't count. If the range is too short for that (under 40 ms), the source is silence outside it and a click is accepted.
6. A jump in reading starts again at the grain before `from`, without fitting it. So after a start in the middle the samples differ a little from playing through; that is accepted, as with speeds in plan 25.

**Tried on 2027-01-01** with a small program of this rule: the length is right to the sample; short sounds (50 ms) are off by at most 4.5 ms from 100 to 300 % and back, at most 12 ms from 100 to 40 %, forwards and backwards; a tone of 440 Hz stays 440 Hz, its level within 2 %; at 100 % the output is the input. A spoken sentence keeps its loudness over time. Nobody has listened to it yet: do that first in this step, with speech, music and footsteps.

- **`AudioPlanEntry`** gets `std::vector<SoundLine> lines`, empty for other clips; `is_unchanged` is false with lines. `gain_at` looks up volume keyframes at the source time of the lines. Fades count in timeline time, as now.
- **`Mixer::Voice`** gets an optional `LineStretch` whose source is its `SoundReader`. `SoundReader` seeks whenever it is asked for something before the end of its last read, and grains overlap. So in both directions the voice reads whole blocks of 48 000 samples and keeps the last three. If plan 25 is built, the stretcher comes where `atempo` would be: after the channels, before the effects, as the source of the `SoundFilter` with rate 1; a clip with points never continues another one's echo (`source_from_sample` is its own start).
- **Transitions:** crossfades exist only on audio tracks, which have no points.
- **Test** (`tests/line_stretch_test.cpp`): the five measurements above, with the same limits and a made-up source; a freeze is silent from 20 ms after its start to 20 ms before its end; no click: a tone of 440 Hz that isn't 0 at the edges of the range (phase 1.1), source of 1000, 1005, 1007 and 1010 ms, at 25, 50, 75, 100, 150 and 300 %, forwards, backwards, loop 2 and "forwards and back": no step between two samples is larger than 1.5 times the largest of the tone (tried: 1.0; without rule 5 up to 17); a ramp to 600 % is silent above 400; reading in blocks of 2400 and of 512 gives the same samples; the sound just outside the range is never heard. The export of a reversed clip with a burst has it at the mirrored time. Measure that five such clips at once take less than 5 % of the time they last.

### 4.8 Window and agent

- `ClipProperties.qml`, under the speed: a button "Change over time" with a menu: Speed up, Slow down, Slow in the middle (ramps over the whole clip: 100 → 300 and 100 → 40 with 2 points, 100 → 40 → 100 with 3), Backwards, Forwards and back, Repeat (2, 3 or 5 times), Freeze here (at the playhead, 1 s), Normal. The ramps are off unless `direction` is `forwards`; Freeze is off if the playhead isn't on the clip; with several clips selected the whole button is off. Instead of the speed slider such a clip shows "Changing speed" and "Normal"; one that was fitted (one line forwards) shows its rounded speed, such as "146 %", and so does its block. A small graph of the speed: 60 px high, the points as lines, not editable.
- `ClipBlock.qml`: a sign for a clip that runs backwards or whose speed changes (icons `rewind`, `activity` from lucide).
- `properties_view.cpp`: `time: {"kind": "ramp" | "reversed" | "custom", "speeds": [{at_ms, speed_percent}]}` with at most 10 speeds, never the points. `ramp` is `forwards`, `reversed` is `backwards`, `custom` is `mixed`. More than 10 lines: the clip is first divided at every freeze, jump and change of direction; then neighbours are joined only within these parts, the part with the most lines first, until 10 are left, each with its mean speed (source length / length). If there are more than 10 parts, the first 10 and `"more": <how many>`. `at_ms` is a timeline time; a speed holds from there to the next one; 0 is a freeze, below 0 backwards; jumps are left out. `is_silent` is shown as for other clips.
- **Prompt:** speeds with `retime_clip`; **a part at one speed** ("half speed from 10 to 14", "slow this moment to 50 %") is still split and a constant speed; only "smoothly", "ramp" or "ease into" is a ramp, for a moment with four points (100, 40, 40, 100) around it, about 300 ms apart (so case H2 of the evaluations stays right); ramps to a song: the fast parts end on the beats from the beat tools; they are heard with their pitch kept from 25 to 400 %, a freeze is silent, and backwards speech can't be understood, so mute it if it disturbs; they are trimmed with `new_start_ms` and `new_end_ms`. The formula for the source position and the line "To shorten or cut a clip whose speed isn't 100 …" must say that neither they nor `source_in_ms` and `source_out_ms` work with a changing speed.
- **Other places:** sentences for the operation and the new rules in `describe.cpp` (`outside_clip` says "… to split it" today); the two tests that count the tools; `Retime` in `evals/support/document.py`.
- Evaluations, next free numbers: "Play the second clip backwards" (its points run from the out to the in point, the project is as long as before), "Freeze the last picture for 2 seconds" (the project is 2000 ms longer, the last 2000 ms show one source time).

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
| loop 2 | lasts 2001; the point at 1000 has `jump`; source at 1501 is 500 |
| fit 400 | speed 250, lasts 400 |
| source 0-60 000, fit 41 000 | points (0, 0), (41 000, 60 000), lasts exactly 41 000 |
| source 0-1001 at 300 % (lasts 334), reversed twice | 300 % again, no points |
| loop 2, split at 1000 | left: an ordinary clip, no `retime`; right: points (0, 0), (1001, 1000), `forwards` |
| the frozen clip, split at 400 | the left half has no `retime` |
| the freeze at the end (below), split at 2000 | the right half: source range 999-1000, both halves show frame 59 |
| `timeline_range` of 500-700 with (0, 600), (400, 1000), (1400, 0) | 0-100 |
| of 0-600 there | 800-1400 |
| of 200-300 with (0, 500), (500, 1000) `jump`, (501, 0), (1501, 1000); `timeline_at` 200 | 701-801; 701 |
| of 0-400 and of 400-1000 with the clip frozen at 400 for 500 | 0-400; 400-1500 |
| 200 % (lasts 500), reversed twice | 200 % again, no points |
| ramp 100 at 0, 300 at 34, source 0-34 (the shortest result at 60 fps) | lasts 17; no two points at the same ms |
| the same with 300 at 20, source 0-20 | `too_short` |
| source 0-1000 at 1600 % (lasts 63), reversed once, then again | points (0, 1000), (63, 0) with `speed_percent` 1600; then 1600 % again, no points |
| source 0-10 at 25 % (lasts 40), loop 2 | (0, 0), (40, 10) with `jump`, (41, 0), (81, 10); `round` 0 up to 40, then 1. The same reversed: (0, 10), (40, 0) with `jump`, (41, 10), (81, 0) |
| that loop, `new_end_ms` 41 | (0, 0), (41, 10): no jump left |
| source 0-1001 at 400 % (lasts 250) and 0-999 (also 250), reversed | both heard; at 401 % and at 24 %, reversed: silent |
| source 0-10 000, fit 2494 (401 %) and fit 2501 (points, 399.8 %) | silent; heard |
| freeze at 1000 (the end) for 2000 | points (0, 0), (1000, 1000), (3000, 1000) |
| the frozen clip, piece from 450 to 850, then from 100 to 300 of that | points (0, 400), (400, 400); then (0, 400), (200, 400); source range 1 ms |
| the ramp 100 → 300, `new_end_ms` 250 | lasts 250, source 0-375 |
| the reversed clip, `new_end_ms` 600 | points (0, 1000), (600, 400); source 400-1000 |
| the reversed clip, `new_start_ms` 300 | points (0, 700), (700, 0); starts where it was |
| loop 2, `new_end_ms` 1500 | lasts 1500, ends at source 499 |
| a normal clip, then the reversed one; roll by 200 | the reversed one: points (0, 800), (800, 0) |
| split the frozen clip at 600 | points (0, 0), (400, 400), (600, 400) and (0, 400), (300, 400), (900, 1000) |

**Keyframes** on the reversed clip: 100 at 200 with `ease_in`, 150 at 800. Stored: (200, 150, `ease_out`), (800, 100, `linear`). At 500 the value is 112.5, as on a clip that runs forwards (`100 + 50·0.5²`). The view shows what was given; adding 120 at 400 with `ease_out` keeps both curves of the others; a new `hold` is refused; on a loop every new keyframe is refused, also through `copy_properties`. **With curves of every kind:** stored (0, `ease_in`), (100, `hold`), (200, `ease_out`), (300, `linear`) on a reversed clip of source 0-300 shows at 0, 100, 200, 300 on the timeline: `ease_in`, `hold`, `ease_out`, `linear`. Sending all of it back with `replace`, changing one value through the window, or adding one at 250 leaves the curves of all other stretches as they were; a `hold` at 0 is refused. **Copied** between two backwards clips of source 0-1000 and 0-500: keyframes at source 1000 and 800 come to 500 and 300.

**Frames** (playback, 60 fps, source 0-1000 at 60 fps): reversed 59, 58, … 0; forwards and back: … 58, 59, 59, 58, …; the freeze at the end: 59 throughout; loop 2: frames 59 and 60 of the project show 59 and 0; a loop whose jump contains the time of a frame shows picture 0 there. **In a project of 60 fps, source 1000-2000, reversed:** a file of 25 fps ends on 25, never 24; of 24 fps on 24; of 60 fps at 10 % on 60; the same with its last picture frozen for 2 s: 60 throughout (60 fps). Source 0-10 007 at 1600 %, reversed: runs through, no jump. A freeze at 400: 24. Split at 600: the left half shows 23 (see `piece`), the right half 24, and so do further pieces of the freeze in the right half. Reversed, frozen at 500 and split in the freeze: left 30, right 29. After the end of the clip with the frozen last picture, in a dissolve: still 59.

Also: later clips follow with `ripple`; dragging the end of a ramp outwards changes nothing, inwards never makes it longer (`timeline_test.cpp`); `split_at_shots` on a reversed clip with three shots; selecting, caption button and label of such clips; `levels_of` of a reversed clip gives the bars of the forward one in opposite order, also with bars of 500 ms, and of a loop twice the same (asked for once with 0-1000 and once with 1001-2001); words of a ramp and of a clip with a freeze come at `timeline_at`, those of a reversed clip not at all; a dissolve into a reversed clip goes on past its end; every rule; project file and schema snapshot (only `points` new). **`tests/preview_test.cpp`** with `footage.mkv`: each frame of a reversed clip is the exact one; the same in an export. The first and last picture of a reversed clip next to a hard cut in the file. **By hand:** a ramp on real footage, backwards at 1080p and 4K, freeze at a cut.

### 4.10 Documents

`plans/results/27-transitions-and-time.md`, one part each; `DECISIONS.md` ("Changing speed is a list of points", "Sound along points has a stretcher of its own", "Transitions get both pictures"), next free numbers; AGENTS.md of the changed folders; the catalog's "Now" column and stage table; the table of parts above; [README.md](README.md). When both parts are built, this file moves to `plans/completed/`.

## 5. Risks

| Risk | What to do |
|---|---|
| Playing backwards is too slow | Measured before anything else is built on it (§4.7) |
| A place still calculates with `speed_percent` on its own, or compares it with 100 | `grep -rn "speed_percent\|retime" src`: everything outside `properties.*` that calculates or compares must go through it (§4.5 has the known ones) |
| The stretched sound is rough with music or beats | Listen first (§4.7a); longer grains (60 ms) are better for music, shorter for footsteps. If none is good enough, tell the user before building on. |
| 17 transitions tempt the model to use a different one at each cut | The sentence in the prompt |

## 6. Decisions

**Decided by the user on 2027-01-01:**

- Clips with a changing speed can be trimmed, also backwards and repeated ones (§4.5).
- Clips that run backwards can have keyframes. Loops, freezes and "forwards and back" can't get new ones yet (§4.5).
- **Clips with a changing speed are heard,** not silent (§4.7a).
- **`fit` gives exactly the length asked for** (§4.6).
- A transition stays centred on the cut.
- These 17 transitions, and one length for all as now (500 ms).
- Part 1 before part 2.

**Decided while building, not confirmed by the user:**

- Part 1: the agent always sees the angle and colour of a transition whose type has them, and the curve only if it isn't the usual one. 360 is refused for types with four directions. The history says "Added a transition (whip pan) to 3 cuts". `--measure-stills` keeps its dissolves. In the window another type keeps the length and nothing else.
- Part 2, document: the points are read in `src/document/time_map.*`, a file of its own next to `properties.*`. One function, `in_other_order`, turns keyframes around in both directions. Points of a ramp that aren't in order are `params_invalid`. A clip that only shows a still moment refuses `normal` and `fit`.
- Part 2, playing: a clip that runs backwards keeps about 500 MB of pictures, 40 to 128 of them, instead of 40; a step back is half of that, and the next one begins as soon as one is used. A freeze right before a part that runs backwards counts as backwards already. While paused only the exact picture is decoded.
- Part 2, sound: a grain that must be moved to stay inside the range may be fitted up to 10 ms around that place, not around its line. `line_stretch.cpp` is compiled with `-O2` in debug builds too, or its tests take minutes.
- Part 2, agent: a clip fitted to a length has the kind `ramp`. On mixed clips `keyframes` says "follow the source", and `animated` lists the properties.
- Part 2, window: signs are only icons, without words. A reversed clip says "Backwards" instead of "Changing speed". The graph shows the speed, with a line at 0. Keyframe buttons are off on mixed clips, and the reason stands under the graph, because a button that is off shows no tip.

**To join after the merge with [plan 25](25-sound.md):**

1. `src/engine/sound/sound_filter.hpp` exists in both. Keep that of plan 25; `SoundSource` is the same.
2. `Mixer::Voice`: the `LineStretch` comes where `atempo` would be, after the channels and before the effects: its `read` is the `SoundSource` of the `SoundFilter`, with rate 1 and no speed in `chain_of`. Its own source must go on through `in_blocks`.
3. `AudioPlanEntry`: both plans add fields. An entry with `lines` never continues another clip's echo, and none continues its own. Its stretcher counts from the clip's start and gives silence before it, so the rule about `source_from_sample` must not be applied to the file here: on a clip that runs backwards `source_start_sample` is the out point.
4. Constant speeds from 25 to 400 % are heard with plan 25. So `is_silent`, `words_are_heard` and `map_to_timeline` must say the same for clips without points; `is_line_heard` has the limits already. A clip without points must keep going through `atempo`, and one with points through the stretcher.
5. `mix_loudness` must ask `source_at` for the time in the file, and count what isn't heard in a clip with points (freezes, too slow, too fast) as silent.
6. `check_sound` builds the chain of each entry; for entries with `lines` without the speed.
7. Texts that say that other speeds are silent: `speed_percent` in `set_clip_properties`, the caption under the slider in `ClipProperties.qml`, `system_v4.md`, and the AGENTS.md of `src/footage` and `src/playback`.

**And with [plan 28](28-masks-and-tracking.md):** `in_other_order` in `src/document/animation.cpp` mirrors the curves that exist now. New ones (`overshoot`, `bounce`) need a rule there: mirrored, or refused like `hold`.
