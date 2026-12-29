# 10: Editing toolkit (speed, framing, sound levels, transitions, looks, rhythm, highlights, keyframes)

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | needs-retest (M2 only) |
| reviewed_revision | Round 3: this file as git blob `909cece`, not committed in that state. Its 6 findings were worked in afterwards and not reviewed again; the user asked for the implementation without another round |
| review_evidence | [Round 1 for the Mac app](critiques/10-editing-toolkit-goldfish-round-1.md), [round 2](critiques/10-editing-toolkit-goldfish-round-2.md), [round 3](critiques/10-editing-toolkit-goldfish-round-3.md), all on 2026-12-27; all findings worked in. Nine rounds in December 2026 reviewed the version for the web app, without reports |
| blocked_by | Footage of the user's own, for the highlight reel that is to be made by hand (§5, M2) |
| next_action | The user makes an edit of their own footage to a song and notes what is missing; then this plan moves to `completed/` |

| Stage | Content | Status | Results |
|---|---|---|---|
| M1 | Clip properties | built 2026-12-29 | [10-m1](results/10-m1.md) |
| M2 | Rhythm and highlights | built 2026-12-29, without `moments`; the check by hand is open | [10-m2](results/10-m2.md), [10-beats](results/10-beats.md) |
| M3 | Transitions and looks | built 2026-12-29 | [10-m3](results/10-m3.md) |
| M4 | Keyframes | built 2026-12-29 | [10-m4](results/10-m4.md) |

**Built differently from the first version of this text,** which is corrected below: the beat tracker (§4.2); `parts` and `starts_there` in `get_beats` and `length_ms` in `find_highlights`, because the model could not calculate the cuts itself (D-034); a new likely mistake, `fade_past_video` (plan 14 §4.3), because the prompt's rule about it made the model trim music that should stay whole; a transition is drawn as a gradient on the timeline, and the badge stands in front. **Left out:** the layer `moments` (O3, step (e) of M2); where the text below names it, it doesn't exist.

**Rewritten on 2026-12-26 for the Mac app.** The version for the web app is `git show 8235db2:plans/10-editing-toolkit.md`; nothing in it applies any more unless it is repeated here. §6 says what became of its decisions. All paths are from the repo root.

**Read first:** the root [AGENTS.md](../AGENTS.md), and the AGENTS.md of each folder that a stage names. Each stage is one goldfish session or more, in the order of its steps.

## 1. Problem

The agent and the user can trim, split, move, delete, cut ranges, add text and manage tracks. They can't change how a clip plays or looks, join clips other than by a hard cut, animate anything, or find moments in footage without speech.

| Family | Example requests | Missing |
|---|---|---|
| Timing | "Half speed on the jump" | Speed |
| Framing | "Zoom in on her face", "put the facecam in the corner" | Scale, position, rotation, fit, opacity |
| Sound | "Music at 40 %, fade it out at the end, mute the clips" | Volume, mute, fades |
| Joins | "Dissolve between the scenes", "flash white on each cut" | Transitions |
| Looks | "Make it warmer", "shake on the impact" | Colour, shake |
| Animation | "Slow zoom out at the end", "a title that fades in" | Keyframes |
| Music | "Cut these clips to the beat of the song" | Beat times, placing many clips at once |
| Good parts | "Make a highlight reel of the action" | A signal for activity without speech |

**The test of the whole plan** is an edit of action footage to a song (§5), because it needs nearly every row. Nothing here is specific to one kind of footage.

**Done when** the cases H1 to H7 (§5) pass in at least 4 of 5 runs (without H1 and H4 if beats are given up, §4.2), and no older evaluation case that passed before gets worse than its bar.

**Not included:** sound of clips whose speed isn't 100 % (O1), speed ramps, reverse, crop by hand, dragging a clip on the preview, effects that stack, blend modes, looking at the edited picture (O8), automatic loudness.

## 2. Technical plan

| Stage | What is added | Unlocks |
|---|---|---|
| **M1 Clip properties** | Optional fields on `Clip`; operation `set_clip_properties` | Speed, zoom, picture-in-picture, mixing |
| **M2 Rhythm and highlights** | Index layers `loudness`, `motion`, `beats`, `moments`; tools `get_beats`, `find_highlights`; operation `place_clips` | Cutting to music, highlight reels |
| **M3 Transitions and looks** | `Clip.transition_in`, five looks; operation `set_transition` | Dissolves, flashes, audio crossfades, colour, shake |
| **M4 Keyframes** | `animations` on clips and texts; operation `set_keyframes` | Moving zoom, fades to black, titles that fade in, volume curves |

Six ideas carry the design:

1. **A property is an optional field.** Absent means "as today". `reflect-cpp` leaves absent optional fields out of the JSON, so old projects, all fixtures and all cases stay as they are, and no schema version changes (tested 2026-12-26).
2. **The params struct is the registry.** The operations' typed structs give the agent its schema, the limits and the descriptions. There is no second list of properties, effects or transitions.
3. **Whole percents, not fractions.** Like times, all values are integers. They need no rule about rounding, and models write them reliably.
4. **A clip with a speed stores its length on the timeline.** Splits and cuts then work in timeline time, exactly as today, and nothing ever has to be nudged by a millisecond (§4.1).
5. **A transition belongs to the clip that comes in.** It is a field, not an object with an id. It moves, goes and is copied with its clip. While it doesn't fit (no clip right before, or too short a clip), it simply has no effect; nothing has to repair it.
6. **One set of playback rules** (`src/playback/`). `scene_at` and `audio_plan` work everything out. Preview and export both use them, so they can't differ.

**Order rule:** a property lands in the document, the operation, the playback rules, the drawing or the mixer, the inspector and the agent **in the same stage**.

**Older versions of the app** ignore fields they don't know and drop them on the next edit (`src/document/AGENTS.md`). That is accepted: there is one user.

**Times:** every time an operation or tool takes or gives is timeline ms, except the fields called `source_…` (as today) and `place_clips` and `find_highlights`, which speak of files that aren't on the timeline (O5).

## 3. Alternatives

| Alternative | Why not |
|---|---|
| A registry of properties, effects and transitions with generic params, as in the web app | It existed to keep Python and TypeScript alike. In one language the struct does it, and `check_params` can't check free-form params. |
| Fractions (`speed: 0.5`) | `src/operations/support/params.cpp` knows no fractions, and comparing them needs tolerances. An integer field can take fractions later without breaking old files. |
| Only the speed is stored, the length is worked out | Each split rounds, so clips drift by a millisecond. The old plan needed two rules and a page for `remove_ranges` alone. |
| Effects as a list on the clip, with ids, order and time ranges | Three more operations. Two looks don't need it: split the clip to limit a look in time, as for speed. Decide again when an effect must be there twice. |
| Transitions as objects between two clips | Ids, references that break, and rules for every edit that moves a clip. |
| Transitions need unused footage on both sides | "Dissolve between these two files" would always fail. `src/playback/` already holds the first or last picture where a file ends. |
| A value or keyframes in the same field | A union of types. `check_params` and small models both handle it badly. |
| `make_montage(song, clips, length)` | The user can't see or change the choices. `place_clips` is one validated step that the agent fills in. |
| `aubio` for beats | GPL-3; the app links statically and stays LGPL-clean. |
| `librosa` for beats | Python. Its method (Ellis 2007) is about 150 lines of C++ (§4.2). |
| *Beat This!* (MIT), a neural beat tracker | The fallback if our own fails the test in §4.2: a model file and a runtime for it. |

## 4. Detailed implementation

`divide(a, b)` is the division in `src/playback/frames.hpp` whose halves go up (a ≥ 0). M1 moves it to `src/document/timeline.hpp`, because the document needs it too; `frames.hpp` includes that already.

### 4.1 M1: clip properties

#### Document

In `src/document/document.hpp`, new fields at the end of `Clip`, all `std::optional`, each in a `rfl::Description<"…", std::optional<…>>` that says its unit and default:

| Field | Type | Absent means | Tracks |
|---|---|---|---|
| `retime` | `Retime {IntBetween<10, 1600> speed_percent; Ms duration_ms;}` | 100 %, as long as its source range | video |
| `volume_percent` | `IntBetween<0, 400>` | 100 | both |
| `muted` | `bool` | false | both |
| `fade_in_ms`, `fade_out_ms` | `Ms`, ≥ 0 | 0 (sound only) | both |
| `opacity_percent` | `IntBetween<0, 100>` | 100 | video |
| `scale_percent` | `IntBetween<10, 1000>` | 100: as `fit` places it | video |
| `x_percent`, `y_percent` | `IntBetween<-100, 100>` | 0: centred. Right and down, in percent of the canvas | video |
| `rotation_degrees` | `IntBetween<-360, 360>` | 0, clockwise | video |
| `fit` | `rfl::Literal<"contain", "cover", "stretch">` | `contain` | video |

An operation that sets a field to its default removes the field, so equal clips have equal JSON. New files `src/document/properties.hpp/.cpp` hold what reads them; nobody else unwraps the optionals:

```cpp
int speed_percent(const Clip&);           // 100 without retime
bool is_silent(const Clip&);              // muted, volume 0, or speed other than 100 (O1)
int volume_percent(const Clip&);          // and one such function per field

/// The source time shown at timeline time `t`, limited to the clip's source range.
Ms source_at(const Clip&, Ms t);
/// Where source time `s` lies on the timeline, limited to the clip.
Ms timeline_at(const Clip&, Ms s);
/// The part of the clip from timeline time `from` to `to`; both inside it or at its edges.
Clip piece(const Clip&, Ms from, Ms to);
/// Changes the source range and keeps the speed.
void set_source_range(Clip&, Ms in, Ms out);
struct Fades { Ms in = 0, out = 0; };
/// The fades that fit: out = min(fade_out, length), in = min(fade_in, length - out).
Fades fades_of(const Clip&);
```

**Speed geometry.** `duration_ms(const Clip&)` in `timeline.hpp` returns `retime->duration_ms` if there is one, else `source_out_ms - source_in_ms`. Everything that uses `duration_ms` or `end_ms` is then right without a change.

- **Both conversions are measured from the middle of the clip,** so that rounding can't add up over many cuts. With `in`, `out`, `start`, the length `D` and the speed `p`:
  - `source_at(t) = divide(max(0, (in + out) * 100 + (2 * (t - start) - D) * p), 200)`, limited to `in`…`out`;
  - `timeline_at(s) = start + divide(max(0, (2 * s - in - out) * 100 + D * p), 2 * p)`, limited to `start`…`start + D`.
  - At 100 % these are `in + (t - start)` and `start + (s - in)`, as today.
- **Setting a speed** or a new source range: `duration_ms = divide((out - in) * 100, speed)`. A speed of 100 removes `retime` and the length is the source range again.
- **`piece`** keeps the speed; its length is exactly `to - from`; its new source edges are `source_at(from)` and `source_at(to)`, and an edge that doesn't change keeps its exact source time. If that leaves no source at all (only at 24 % or slower): `out = min(in + 1, clip.out)`, `in = out - 1`.
- **Invariants** (`invariants.cpp`): `source_out_ms > source_in_ms`; with `retime`, `speed_percent != 100` and `|duration_ms * speed - (out - in) * 100| <= 100 + speed`; no field that belongs to video tracks on an audio track's clip. Fades may be longer than the clip: `fades_of` says what is heard, so a clip that is shortened and made longer again has its old fades back.

Checked on 2026-12-27 with 48,000 random runs at 10 to 1600 %, of up to 60 edits each (cuts from left to right, splits, both drags below, new speeds): the limit was never passed, neighbouring pieces met at the same source time, and the outer source times stayed. An earlier formula, measured from the clip's start, broke the limit after about eight cuts at 50 % ([goldfish round 1](critiques/10-editing-toolkit-goldfish-round-1.md), finding 1).

| Clip (`in`–`out`, start 0) | Speed | Length | Then |
|---|---|---|---|
| 0–10000 | 50 | 20000 | |
| 0–10000 | 300 | 3333 | |
| 0–10000 | 30 | 33333 | |
| 1000–11000 | 50 | 20000 | split at 5000: 1000–3500 for 5000 ms, and 3500–11000 for 15000 ms |
| 1000–11000 | 50 | 20000 | `remove_ranges` 4000–6000: 1000–3000 for 4000 ms, and 4000–11000 for 14000 ms at 4000 |

**Notation** (`notation.cpp`): a clip with a speed ends in ` 50%`: `[c1 0s-20s a1@0s 50%]`. `evals/support/notation.py` does the same.

#### Existing operations

| Where | Change |
|---|---|
| `split_clip`, and `cut` in `remove_ranges` | Build both sides with `piece`. **Where one clip becomes two**, the left loses `fade_out_ms`, the right loses `fade_in_ms`. A clip that is only shortened keeps both. |
| `trim_clip` | `set_source_range`. The minimum length and the ripple use the new timeline length. |
| `ripple()` in `common.cpp` | Its message for `ripple_blocked` ends with advice that fits only cuts ("Use remove_ranges …"). That sentence becomes a parameter with today's text as the default. |
| `read_tools.cpp` | `ClipView` gets `std::optional<rfl::Generic::Object> properties`: only fields that are set, under the names that `set_clip_properties` takes (`{"speed_percent": 50, "muted": true}`). **It shows what plays:** fades come from `fades_of`, and a fade of 0 is left out. Left out if empty, so existing answers don't change. Built by `properties_view(const Clip&)`, declared in `src/operations/support/properties_view.hpp`. |
| `src/timeline/drag.cpp` | With `least = ceil(shortest * speed / 100)` and `span(ms) = max(least, floor(ms * speed / 100))`: **right edge:** `out = in + span(end - start)`, at most the file's length. **Left edge:** `in = out - span(clip end - new start)`, at least 0, and the new start at least 0 without ripple. Without ripple the clip then moves by *old length − new length*, so its right edge stays put. **If the snapped edge is where the edge is now, nothing changes:** check this first, because `span` of an unchanged length can differ by a few ms (10 s at 300 %: 3333 ms, `span` 9999). A drag never passes the edge it snaps to (rounding down); it can stop up to `100 / speed + 1` ms before it: 11 ms at 10 %, 1 ms from 200 % on. The two operations of a left drag stay two. |

`remove_ranges`, `make_room`, the shifting in `ripple` and the overlap checks need nothing else, because they work in timeline time.

#### Operation `set_clip_properties`

`src/operations/edits/set_clip_properties.cpp`, with `edit_spec`:

- **Params:** `clip_ids` (1 to 500), and optionally `speed_percent` and every field of the table but `retime`, with the same limits, and `ripple` (default **true**), which counts only with `speed_percent`. Limits are checked by the schema and give `params_invalid`.
- **Checks first,** for all clips, then the changes. All or nothing. A repeated id counts once.
- **Speed with `ripple=true`:** each clip keeps its start, and what starts at or after its old end moves by the change in length, as in `trim_clip`. For several clips:
  1. Note the old end and the change in length of each clip whose length changes. Clips with the same old end form a group (they are on different tracks).
  2. If two of these clips overlap in time but differ in old end or in change: `stacked_clips`. Moving the later items for one would tear a gap for the other.
  3. From the group with the latest old end to the earliest: set the new lengths of the group, then call `ripple()` **once**, with all its tracks as the edited ones, its old end and its change.
- **Speed with `ripple=false`:** nothing else moves; after all changes, `check_overlap` for each clip. This is for a clip on a track above the main video: slowing a B-roll clip must not move the video below it.
- **Example:** c1 on Main and c2 on a sync-locked track above, both 0–10 s and both followed by a clip at 10 s. Both to 50 % in one call: both 0–20 s, and both followers start at 20 s. Both to 200 %: 0–5 s, followers at 5 s.
- **Fades** are checked against the new length. Both given: they must fit together. Only one given: it must fit alone, and the stored other one is shortened to the rest (0 removes it).

| Rule | When | `field` |
|---|---|---|
| `clip_not_found`, `track_locked` | as elsewhere | `clip_ids.<i>`; `track_id` |
| `nothing_to_change` | no property given | null |
| `property_not_applicable` | a video property for a clip on an audio track; the message names both | the property |
| `speed_unsupported_on_audio` | `speed_percent` other than 100 on an audio track (O1) | `speed_percent` |
| `too_short` | the new length is under one frame | `speed_percent` |
| `ripple_blocked` | from `ripple()`; the advice is "Use ripple=false, or turn off sync_lock on that track with update_track." | null |
| `stacked_clips` | see above; the message names both clips and says: "Use ripple=false, or change only one of them." | `clip_ids.<i>` of the later id |
| `overlap` | with `ripple=false`, a clip got too long for its gap | `speed_percent` |
| `fades_too_long` | the given fades don't fit into the clip at its new length. | `fade_out_ms`, or `fade_in_ms` if only that is given |

**Description for the agent:** "Change how clips play and look: speed, volume, fades of the sound, size, place, rotation, opacity. Give every clip that should get the same values in one call. A clip whose speed isn't 100 is silent. Changing the speed moves everything after the clip; for a clip on a track above the main video use ripple=false, so that the video below stays. To change only a part of a clip, split it first."

Also in this step: `specs.hpp`, `registry.cpp`, `CMakeLists.txt`; `describe_operation` ("Changed the speed of a clip to 50 %", "Changed volume and fade out of 9 clips"); `plain_message` for the new rules ("Speed works only for clips on video tracks.", "The fades are longer than the clip.", "These clips lie over each other. Change them one at a time, without moving what comes after.", "That doesn't fit this kind of clip.").

#### Playback rules

`src/playback/scene.hpp`: `VideoLayer.rect` becomes `Placement place`, `VideoLayer` also gets `int speed_percent = 100`, and `LayerPicture.rect` (`src/engine/preview.hpp`) becomes `Placement place` too.

```cpp
/// Where and how a picture is drawn. Lengths in canvas pixels.
struct Placement {
  double centre_x = 0, centre_y = 0, width = 0, height = 0;
  double rotation = 0;                            // degrees, clockwise
  double opacity = 1;
  double left = 0, top = 0, across = 1, down = 1; // the part of the upright picture that is used
};
Placement placement_of(const Clip&, const SourceFacts&, int canvas_width, int canvas_height);
/// A whole picture in `rect`, as before this plan.
Placement placed(const Rect& rect);
/// Hides everything below it.
bool covers(const Placement&, int canvas_width, int canvas_height);
```

With the picture `w × h`, the canvas `W × H` and *base* being `contain_rect` for `contain` and the whole canvas otherwise: `width = base.width × scale / 100`, height likewise; `centre_x = base centre + x_percent × W / 100`, y likewise.

- **`cover`:** if `w × H > W × h`, `across = (W × h) / (w × H)` and `left = (1 - across) / 2`; otherwise `down = (H × w) / (W × h)` and `top = (1 - down) / 2`.
- **`covers`:** opacity 1, rotation 0, and the four edges reach the canvas' edges.
- **Examples:** 1920 × 1080 in the same canvas at scale 30, x 35, y 35: centre (1632, 918), size 576 × 324, so it touches the corner. A 1080 × 1920 picture with `cover` in 1920 × 1080: `down` 0.31640625, `top` 0.341796875.

**`source_frame`** with speed `sc` (100 gives today's formula), `n` the project frame and `f0` the clip's first one:
`divide(max(0, source_in × fps × 100 + (n − f0) × 1000 × sc) × rate.num, 1000 × fps × 100 × rate.den)`, limited to the file's frames. This is measured from the clip's start, unlike `source_at`, so the first frame is always the in point (DECISIONS 018); the two differ by a few ms at most. Example: 30 fps file, 60 fps project, 50 %, `n − f0 = 10`: 2.5, so frame 3.

**`audio_plan`:** `is_silent` clips get no entry. `AudioPlanEntry` gets `double gain = 1` (`volume_percent / 100`), `std::int64_t fade_in_samples = 0, fade_out_samples = 0` (from `fades_of`, ms × 48), and a pure function that the mixer calls:

```cpp
/// How loud sample `at` of the entry is, `at` counted from its start.
double gain_at(const AudioPlanEntry&, std::int64_t at);
// gain * min(1, at / fade_in) * min(1, (length - at) / fade_out); a fade of 0 counts as 1
```

#### Drawing, mixing, playing

- **Shaders** (`src/engine/drawing/shaders/`): the block of `video.vert`/`.frag` gets `place` (centre and size in canvas pixels), `source` (left, top, across, down), `canvas` (width, height, cos, sin) and `more` (opacity, soft edges), in that order after `turn`, before `options`; `VideoBlock` in `frame_drawer.mm` mirrors it. The vertex: `at = turn × (source.xy + corner × source.zw)`; `offset = (corner − 0.5) × place.zw`; `position = (place.xy + (offset.x cos − offset.y sin, offset.x sin + offset.y cos)) / canvas.xy`.
- **Colour out** is multiplied by its opacity, and the video pipeline blends like the image pipeline (`blend = true`).
- **Soft edges** only for a rotation other than 0: opacity × `clamp(min(d.x, d.y) + 0.5, 0, 1)` with `d = min(corner, 1 − corner) / fwidth(corner)`. Upright pictures stay as sharp as now.
- **Mixer** (`mixer.cpp`): multiplies each sample with `gain_at`; skips that if the gain is 1 and there are no fades. The limit to −1…1 stays the last step.
- **Preview** (`preview.cpp`): `want(us, …)` looks ahead by `kAheadUs × speed_percent / 100`, in `current` (from the layer) and in `prepare_upcoming` (from the clip), because the file runs faster than the clock. A fast 4K clip may still fall behind; then the nearest picture is shown, as today, and the export is exact.
- **Export** (`ExactPictures::get`): passes `place` on. `video_item.cpp` and the tests that build a `LayerPicture` use `placed(...)`.

#### Footage on the timeline

- `src/footage/footage.cpp`: `clip_range` and the clip's words use `timeline_at`. Clips with a speed other than 100 give no words and no silences, because nobody hears them; shots stay. Muted clips keep theirs: "where I say …" may still be meant.
- `src/footage/search.cpp`: `on_timeline` with `timeline_at`.
- `src/footage/edit_issues.cpp`: `cut_in_word` keeps its offset, because a cut word may reach past the clip and `timeline_at` would limit it; it skips `is_silent` clips, so the offset is always right; `goes_on` also needs equal speed. The pieces of a split still meet at exactly the same source time.
- `src/agent/tools/frame_tools.cpp`: `source_at`.

#### Window

- **Inspector:** the slider for the font size becomes a control of its own, `controls/ValueSlider.qml` (label, `from`, `to`, `stepSize`, `value`, unit, signal `committed(value)`, one edit when it is let go). A clip gets three sections. **Speed:** 10 to 400 in the slider, any allowed value in a number field next to it; hidden on audio tracks; the caption "Silent at speeds other than 100 %" if it isn't 100; a switch "Move what comes after", which sets `ripple` and is on for clips of the main track (`main_track`) and off for others whenever another clip is selected. **Sound:** volume 0 to 200 in the slider, field to 400; mute; fade in and out as `TimeField`. **Picture** (video tracks): fit as `Segmented`, scale 10 to 400 with a field to 1000, x, y, rotation −180 to 180, opacity. Each section has "Reset".
- **`EditorSession`:** `changeClip(const QVariantMap& changes)` sends `set_clip_properties` for the selected clip, as `changeText` does. `selection()` gives every property with its default filled in, the fades from `fades_of`, `trackKind`, and `onMainTrack`.
- **Timeline:** `ItemRow` gets `badge`, shown in front of `detail` (at the end it was cut off on short clips): `50 %` for a speed, `muted`, or both.
- Nothing can be dragged on the preview yet.

#### Agent

- Prompt (`system_v4.md`): the source position becomes `source_in_ms + (T − timeline_start_ms) × speed_percent / 100`, "speed_percent is 100 unless the clip's properties say otherwise". For a part of a clip with a speed, use `split_clip` and `remove_ranges`, not `trim_clip`.
- Take "speed changes, volume, resizing" off the list of what isn't supported (line 15); "cropping" stays in it. Add: "Part of a clip: split around it, then set the property on the new piece. Picture-in-picture: a clip on a video track above, scale_percent about 30, x_percent and y_percent 35 for a corner. Fades of `set_clip_properties` are for sound only. If music is longer than the video, trim it to the video's end before fading it out: the end of the video is the end of the music. To lower or mute all clips, give all their ids in one call, or mute the track."

#### Tests

- `tests/cases/operations/properties.json`: every rule of the table; the speed examples above; a split and a cut of a clip with speed and fades; a trim that keeps the speed; a speed change that moves text and is blocked by a sync-locked clip; the stacked example above in both directions, `stacked_clips`, and `ripple=false` with and without room; **30 cuts of odd lengths in a clip at 50 % with one `remove_ranges`**; a fade that is longer than a trimmed clip and comes back when the clip is made longer. `operation_cases_test.cpp` reads an optional `expect.properties`: clip id to the exact `properties` of `get_project`.
- `tests/cases/playback/`: rows with speed, `is_silent` clips, and gains at given samples (volume 50 with a fade in of 500 ms: 0.25 at sample 12000). A new file `placement.json` with the examples and one row per `fit`.
- `drawing_test.cpp`: a clip at half opacity over another; scaled, moved and turned by 90°; `cover`. `preview_test.cpp` and `export_test.cpp`: a clip at 200 % shows the right frame numbers. `timeline_test.cpp`: dragging both edges of a clip at 50 % and 300 %, also down to the shortest length, and back to where the edge was. `app_test.cpp`: `changeClip`, undo.
- `schemas/document.schema.json` with `UPDATE_SNAPSHOTS=1`; read the diff. **No file in `tests/fixtures/` may change.** Two tests count the tools exactly and need the new number with each operation or tool, in every stage: `operations_test.cpp` (compare with `expected.size() + 1`, as only the fixture's tools must be equal) and `agent_test.cpp` (`expected.size() + 5` becomes 6).
- `evals/support/document.py` gets the fields (all `None` by default) and `duration_ms` with `retime`. Then the older evaluations, once, because the prompt changed.

**Steps:** (a) document, existing operations, footage, drags; (b) the operation, view and prompt; (c) playback rules, drawing, mixer; (d) inspector and timeline; (e) fixtures and cases H2, H7 (§5). A property that can be set but not seen must not reach `main`: push a, b and c together.

### 4.2 M2: rhythm and highlights

#### Layers

`src/footage/footage.hpp`. **They must be `std::optional<Layer<…>>` in `FootageLayers`:** with a plain `Layer`, reading the index of an existing project fails as a whole and `ProjectFile::footage` returns an empty one (tested 2026-12-26). Absent means "never tried" and counts as pending.

```cpp
/// One value per 100 ms: window i covers [i * 100, (i + 1) * 100).
struct LoudnessData { int whole_db10 = -700; std::vector<int> windows; };  // tenths of LUFS, >= -700
struct MotionData { std::vector<int> windows; };           // difference to the picture before, 0-10000
struct Beat { Ms at_ms = 0; int strength = 0; };           // 0-100, 100 is the file's strongest
struct BeatsData { int bpm = 0; std::vector<Beat> beats; };
struct Moment { Ms at_ms = 0; std::string caption; };
struct MomentsData { std::vector<Moment> items; };
```

| Layer | For | How |
|---|---|---|
| `loudness` (`analysis/loudness.*`) | files with sound | `run_filters(audio, "aresample=async=1:first_pts=0,ebur128=metadata=1")`: a frame each 100 ms. **Without `aresample`, a hole in the sound shifts everything after it** (3.3 s in `beeps_48.mkv`). Window `i` is `lavfi.r128.M` of frame `i + 1`: the 400 ms around the window's start, so that a rise isn't seen early (with `i + 2`, `biggest_rises` named the beat before the drop in 7 of 24 generated songs). The last window repeats the last value; below −70 or not a number counts as −70. `whole_db10` is the last `lavfi.r128.I`. **Not** the short-term value `S`: it averages 3 s and can't place a moment. |
| `motion` (`analysis/motion.*`) | files with video | `run_filters(video, "fps=10:start_time=0,scale=160:-2,format=gray,scdet=threshold=100")` (`start_time`, because a picture can begin late): `lavfi.scd.mafd` (0 to 100) × 100, rounded. Then the median of each window and its two neighbours, which removes the jump at a hard cut. |
| `beats` (`analysis/beats.*`) | files with sound and **without** video (O14); others `skipped`, "not a music file" | see below |
| `moments` (`analysis/captions.*`) | files with video, with a vision model | O3: one caption for each of the file's 20 best highlights (below, `min_gap_ms` 2000), from frames at −500, 0 and +500 ms, limited to the file |

Time for the hour-long test file with the `ffmpeg` tool: 7 s for motion, 5 s for loudness.

**`analyze`:** `loudness` and, for audio-only files, `beats` run first in the lane of the shots; `motion` runs after the shots and before the captions; `moments` last. The transcript's lane isn't touched, so its first words come as early as now. All are whole or nothing, except `moments`, which goes on where it stopped. A file that has neither loudness nor motion gets no moments: `skipped`, "nothing to go by".

**Captions:** the workers, retries and the giving-up in `caption_shots` move into one function that both layers use: a list of frame times per caption, and a prompt. The prompt for moments: "These are 3 frames, half a second apart, from a video. In one sentence of at most 15 words, say what happens. No preamble."

**Existing projects** get the new layers by themselves the next time they are open: `has_work` counts them, the vision ones only with a key. `LayerName`, `describe` in `indexer.cpp`, `describe_index` in `models.cpp` and `run_analyze_command` learn the new names. The footage log, `TimelineFootage::pending` and the library summary ignore them.

**Beats.** The method of Ellis (2007), as in `librosa` (ISC licence), written new. Sound from `read_sound_parts` (16 kHz, mono), one part after the other; the tail of a part is kept for the next.

1. **Onsets of all bands:** a frame every 160 samples, 512 samples long, centred, Hann window, `av_tx` (`AV_TX_FLOAT_RDFT`, `libavutil/tx.h`). 40 triangular mel bands from 30 to 8000 Hz (`2595 log10(1 + f / 700)`) over the magnitudes; `log(1 + x)`; `onset[t]` is the mean over the bands of the rise since the frame before, falls counting as 0. Before the first frame there is silence (all bands 0), so that a beat at 0 counts. **Onsets of the bass:** the same rise of `log(1 + mean magnitude)` over the bins from 31 to 125 Hz. `onset = all + bass · std(all) / std(bass)`, so that both count the same.
2. **Tempo:** `a(l)` is the autocorrelation of `onset − mean`. For each period `p` from 30 to 120 frames, the sum over `k` = 1 to 4 beats of the highest `a` within `k / 2` frames of `k · p`, times `exp(−0.5 log2(p / 50)²)`. The best one is the period `P`; `bpm = round(6000 / P)`. Over one beat alone, 1.5 beats can look as good.
3. **Beats:** divide `onset` by its standard deviation and smooth it with `exp(−0.5 (32 k / P)²)`, `|k| ≤ P`, to get `local`. For each frame, `score[t] = local[t] + max(0, best)`, where `best` is the maximum of `score[t − d] − 300 ln(d / P)²` for `d` from `round(P / 2)` to `2 P`; remember `d` if `best > 0`. Start at the best score of the last `2 P` frames and walk back.
4. **Strength:** the highest `onset` within 3 frames of the beat, in percent of the file's highest. Beats under 5 are dropped. No sound, or `onset` all 0: no beats, `bpm` 0.

The first prototype, without bass, with one beat of autocorrelation and 100 instead of 300, found 99 to 100 % of the beats within 10 ms on seven generated drum loops from 90 to 140 BPM. At 174 BPM it took every second beat, and at 68 every half beat, which every tracker of this kind does. On the song of §5 it found all 180 beats, the first at 0.

**First step of M2, before anything else is built on it (O2, changed):** `analysis/beats.*`, then a test on two real songs with known beats. The user supplied the songs and chose this test (2026-12-29) instead of beats tapped by hand. The files lie in `data/eval/beats/` on the user's Mac: `<name>.mp3` and `<name>.txt`, one beat in ms per line, from the start of the file. They are for private tests only and never go into git.

| Song | Tempo | First beat | Last sound | Where the answer comes from |
|---|---|---|---|---|
| `ahh-yea` | 140.00 BPM | 268 ms | 118831 ms | Published as 140 (or 70, counted at half speed); a fixed grid fits the file at 140.00 from beginning to end |
| `still-love-you` | 111.00 BPM | 45 ms | 151091 ms | The audio only, nothing published: the bass drum is the beat, the hi-hat the off-beat. Not confirmed by ear |

Beat `k` is at `first + k · 60000 / tempo`, rounded, up to the last sound; that makes the `.txt` files again if they are lost.

- **Comparison:** `evals/compare_beats.py` compares them with the `beats` of `editor-cli analyze`, without beats after the last sound. It prints for each song the share of the tracker's beats on the beat (within 50 ms), on the off-beat (within 50 ms of the middle between two) and elsewhere, and the share of the known beats found.
- **Pass, for both songs:** at least 90 % of the tracker's beats lie on the beat; **the off-beat doesn't count**, because a cut there is half a beat late. And at least 45 % of the known beats are found, so that every second beat is enough, but a few safe ones aren't.
- **Passed on 2026-12-29** with the method above: `ahh-yea` 100 % on the beat and 96 % found, `still-love-you` 99 % and 96 %, nothing on the off-beat ([results](results/10-beats.md)). **The first prototype didn't pass:**

| Song | On the beat | Off-beat | Elsewhere | Known beats found |
|---|---|---|---|---|
| `ahh-yea` | 100 % | 0 % | 0 % | 98 % |
| `still-love-you` | 33 % | 60 % | 8 % | 32 % |

  In `still-love-you` it keeps the tempo but changes between bass drum and hi-hat. What helped: the bass counting as much as all bands together, four beats of autocorrelation, and more steadiness.
- **The layer `beats` isn't merged to `main` before the test has passed:** `has_work` doesn't look at a layer's version, so projects would keep the beats of an older tracker.
- **If it still fails:** stop and decide on *Beat This!* with the user; the rest of M2 without `beats`, `get_beats` and H1 can go on. If beats are given up for good, H1 and H4 are too.

Two songs are a small test: passing it doesn't show that every kind of music works. Results go to `plans/results/10-beats.md`.

**No downbeats** (replaces O20). The strongest beat is mostly the snare on 2 and 4, so the old rule would name the wrong one.

#### Highlights

`src/footage/highlights.hpp/.cpp`, pure; `analysis` and `agent` may both use `footage`.

- **Level** (O4): `loudness` and `motion` are each stretched from their own 10th to 99th percentile (nearest rank) to 0–1; below 0 is 0, above 2 is 2, so that in a long file the few best still differ. If the two percentiles are less than 10 (1 LU) or 10 (0.1 %) apart, all are 0. `score = (L + M) / 2`, then the mean of the window and two on each side (fewer at the ends). Without one of the layers its part is 0.
- **Peaks:** the highest score first, the earlier one if equal, skipping windows less than `min_gap_ms` after or before a chosen one, and scores under 0.05 (noise in quiet places; otherwise they fill up the list). A peak's time is its window's middle.

```cpp
struct Highlight { std::string asset_id; Ms at_ms = 0, source_in_ms = 0, source_out_ms = 0; double score = 0; };
std::vector<Highlight> find_highlights(const AssetInfo&, const FootageLayers&, Ms min_gap_ms, std::size_t limit);
```

#### Agent tools

`src/agent/tools/music_tools.cpp` and `highlight_tools.cpp`, declared in `perception_specs.hpp`, added at the end of `perception.cpp`.

**`get_beats(start_ms?, end_ms?, parts?)`**: beats of the clips on audio tracks in `[start, end)`, default the whole project. Answer: `clips` (`clip_id`, `bpm`), `beats` (`at_ms`, `strength`, `loudness`), `biggest_rises`, `missing` (`clip_id`, `reason`: `not indexed yet`, `not a music file`, `muted`, `unknown: indexing failed`), and `truncated_at_ms` after 400 beats. `loudness` is the mean of the windows from 1.5 s before to 1.5 s after, in LUFS, null without the layer. `biggest_rises`: the three beats where the mean of the 3 s after is most above that of the 3 s before, at least 3 LU, best first, at least 5 s apart: that is "the drop". Each has `at_ms`, `rise` (LU, one decimal) and `starts_there`, the id of the main track's clip that starts within 100 ms of it, or null. With `parts` (1 to 200), which needs `end_ms`, the answer has `parts` instead of `beats`: `start_ms`, `end_ms` and `length_ms` of that many pieces without gaps, each cut on a beat (D-034). Beats without 3 s of the file's sound on both sides don't count. A beat's window is `at / 100`, rounded down, with `at` in source ms; "after" is that window and the 29 behind it, "before" the 30 in front of it. The mean for `loudness` is the 15 windows before that window and the 15 from it on.

**`find_highlights(asset_ids?, min_gap_ms = 2000, limit = 20, length_ms?)`**: over the library's files with video, or those given; `limit` to 50, `min_gap_ms` 0 to 60000. The best of all files together, each with `asset_id`, `filename`, `at_ms`, `source_in_ms` and `source_out_ms` (1.5 s on each side, limited to the file; with `length_ms` a range of that length around the moment, moved to lie inside the file; at most 20 s), `score` (two decimals), `caption` (a `moments` caption within 1.5 s, else the caption of the shot there, else null) and `on_timeline`, from `shown_parts`, which moves from `search.cpp` into `search.hpp`, so that both tools use it. `not_indexed_yet` lists files where `loudness` or `motion` is still pending; they are left out. Rules: `asset_not_found`, `asset_has_no_video`, field `asset_ids.<i>`.

#### Operation `place_clips`

`place_clips(clips, track_id?, new_track?)` with `clips`: 1 to 200 of `{asset_id, source_in_ms, source_out_ms, timeline_start_ms}`. Without a track: the main track. `new_track` as in `add_clip` (`NewClipTrack`, `check_one_destination`).

- Nothing moves. Each clip follows the rules of `add_clip` (move them from `add_clip.cpp` to `support/placement`, both use them): file kind, source range, shortest length, `overlap` with what is there. Two new clips that overlap: `clips_overlap`, on the later one in time.
- Fields: `clips.<i>.<name>`. Ids are asked for and returned in the order given, a new track's first.
- `describe_operation`: "Added 9 clips", plus " on a new video track". `plain_message` for `clips_overlap`: "Two of the new clips overlap."

**Prompt:** `place_clips` and `find_highlights` join the list of tools with source times. A section "Editing to music": put the song on a new audio track with `sync_lock=false`; `find_highlights` with the length of a clip; `get_beats` with the number of clips as `parts`; the model only pairs them, and doesn't calculate; one `place_clips`, on the main track if it is empty, else on a new video track; trim the song to the end of the video. "Beats are only known for audio files, not for videos."

#### Tests

- `analysis_test.cpp`, with files made by `ffmpeg` and committed to `tests/fixtures/media/` (each under 100 KB): clicks at 120 BPM, louder in the second half (beats within 20 ms, the first at 0, `bpm` 120); a tone of 1 s in quiet (loudness places it within 200 ms); the existing `beeps_48.mkv`, whose sound has a hole (200 windows, and the beeps after the hole in the right place); a moving picture between still ones with a hard cut (motion there, none at the cut). `moments` with the scripted model, stopped and continued.
- `footage_test.cpp`: percentiles, ties, gaps, a missing layer, a flat file, scores under 0.05. `project_test.cpp`: an index stored without the new layers loads with the old ones.
- `cases/operations/place_clips.json`; `agent_test.cpp`: both tools, missing layers, truncation; `biggest_rises` names the beat at which the loudness rises, also if that beat is given 10 ms early.
- `evals`: `support/footage.py`, `layers_json` and `build_index` know the new layers; delete the cached indexes.

**Steps:** (a) `beats` and its test on songs; (b) `loudness`, `motion`, highlights; (c) `place_clips`; (d) both tools and the prompt; (e) `moments`; (f) cases H1, H3.

### 4.3 M3: transitions and looks

#### Transitions

`Clip` gets `std::optional<TransitionIn> transition_in`, described as "How this clip follows the one before it": `{type: "dissolve" | "dip_to_black" | "dip_to_white" | "crossfade", duration_ms}`.

`src/document/transitions.hpp/.cpp`:

**The stored transition is what was asked for; `active_transition` says what plays.** Everyone uses it: `scene_at`, `audio_plan`, the engine, the agent's view and the window.

```cpp
struct ActiveTransition { const Clip* before; TransitionType type; Ms duration_ms; };
/// How clips[i] comes in, for a track's clips in order of time. Nothing if it is a hard cut.
std::optional<ActiveTransition> active_transition(const std::vector<Clip>& clips, std::size_t i, Ms min_duration_ms);
```

- **Neighbours:** the clip before it on the track ends at most one frame (`min_duration_ms`) earlier. Without one there is no transition.
- **Longest:** the shorter of the two clips' lengths. Each side then takes at most half a clip, so two transitions never meet. A stored duration above it plays as the longest.
- **Shortest:** `2 × min_duration_ms`, which is at least two frames. If the longest is less than that, there is no transition.
- **Window:** with `h` = half the active duration (whole number) and `cut` the clip's start, from `project_frame(cut − h)` to `project_frame(cut + h)`: frames `fA` to `fB`, without `fB`. Progress of frame `n`: `p = (n − fA + 1) / (fB − fA + 1)`.

During the window both clips are shown: `source_frame` simply goes on before the start and after the end. **Where a file has nothing more, it holds its first or last picture**, which `source_frame` does already. No unused footage is needed.

| Type | Tracks | What is drawn |
|---|---|---|
| `dissolve` | video | the outgoing clip, over it the incoming one with opacity × `p`. The outgoing one keeps its opacity if the incoming one, without `p`, `covers` the canvas; otherwise its opacity is × `(1 − p)`, so that what sticks out fades instead of vanishing at the end. Where both are seen, the second is slightly darker halfway |
| `dip_to_black`, `dip_to_white` | video | the outgoing clip for `p < 0.5`, else the incoming one; over it a `SolidLayer {bool white; double opacity;}` on the whole canvas with `2p`, or `2 − 2p` from 0.5 on |
| `crossfade` | audio | the two sounds overlap in the window; one falls to 0 while the other rises, in straight lines |

Example at 30 fps: cut at 5000, 500 ms: `fA` 143, `fB` 158; frame 143 has `p` 1/16, frame 150 has 0.5.

**Sound under a video transition** still changes at the cut (O11). For `crossfade`, `audio_plan` extends both entries to `sample(cut − h)` and `sample(cut + h)`, the incoming one's `source_start_sample` going back by as much (before 0: `SoundReader` gives silence), and sets the new `crossfade_in_samples` and `crossfade_out_samples`, two more factors in `gain_at`. A clip's own fades are counted from the extended edges. If one side is silent, the other is still extended.

**No upkeep.** No operation repairs or removes transitions, and none fails because of one (O10). A clip that is moved away has a hard start, and has its transition again when it lies behind a clip, whichever that is: it is how this clip comes in. This also keeps the next clip's transition while a drag of a left edge is applied, whose two operations leave a gap in between. **Only this changes the field:** where one clip becomes two, the right piece has no `transition_in`.

**Operation `set_transition(clip_ids, type, duration_ms = 500)`**; `type` also `none`. `clip_ids`: 1 to 500 clips **that come in**, so one call can do all cuts. Rules: `clip_not_found`, `track_locked`, `no_clip_before` (`clip_ids.<i>`), `transition_kind_mismatch` (`type`: `crossfade` only on audio tracks, the others only on video tracks; the message names the right one), `transition_too_long` and `transition_too_short` (`duration_ms`; the message names the limit). These compare with the longest and shortest of the clip as it is now. `none` needs no clip before it; if none of the clips has a stored transition: `nothing_to_change`. `describe_operation`: "Added a dissolve to 3 cuts", "Removed the transition of a clip". `plain_message`: "There is no clip right before this one.", "That transition doesn't fit this kind of track.", "The transition is longer than one of its clips.", "The transition is too short to be seen." The description says: "A crossfade between video clips is a dissolve."

#### Looks

Five more optional fields on `Clip`, in `set_clip_properties`, for video tracks:

| Field | Limits | In `video.frag`, on the finished colour, in this order |
|---|---|---|
| `brightness_percent` | −100 to 100 | `rgb × (1 + b)` |
| `contrast_percent` | −100 to 100 | `(rgb − 0.5) × (1 + c) + 0.5` |
| `saturation_percent` | −100 to 100 | `mix(vec3(dot(rgb, vec3(0.2126, 0.7152, 0.0722))), rgb, 1 + s)` |
| `warmth_percent` | −100 to 100 | red × `(1 + 0.2 w)`, blue × `(1 − 0.2 w)` |
| `shake_percent` | 0 to 100 | not in the shader, see below |

`b`, `c`, `s`, `w` are the values / 100. Limit to 0–1 once, at the end. `VideoLayer` gets `Look look` with the four numbers, `LayerPicture` too, and the shader's block `look` (a `vec4`).

**Shake** moves the `Placement` in `scene_at`: with `i = shake / 100`, `centre_x += nx × i × 0.04 × W`, `centre_y += ny × i × 0.04 × H`, and `width`, `height` × `(1 + 0.08 i)` about the centre, so the edges stay covered. `src/playback/shake.hpp/.cpp` gives `nx` and `ny`:

- `s` is the exact source time in ms, `source_in + (n − f0) × 1000 / fps × speed / 100`, as a `double`; `u = s / 1000 × 10` (ten jolts a second), `k = floor(u)`, `f = u − k`, `w = f² (3 − 2f)`.
- `h(k, axis) = mix(seed + k × 0x9E3779B1 + axis × 0x632BE5AB) / 2³² × 2 − 1` in `std::uint32_t`, with `mix` = MurmurHash3's `fmix32` and `seed` = FNV-1a (32 bit) of the **asset id**. Pieces of a split clip therefore shake as one.
- `nx = h(k, 0) + (h(k + 1, 0) − h(k, 0)) × w`; `ny` with axis 1.

For asset `a1` (seed 472168615):

| `s` | `nx` | `ny` |
|---|---|---|
| 0 | −0.244256 | 0.327862 |
| 1000 | 0.619621 | 0.266223 |
| 1234 | −0.738081 | −0.587835 |

#### The rest of the app

- **`scene_at`:** a track can give two layers, and a `SolidLayer`, which joins `SceneLayer` and the variant in `PreviewFrame`. `FrameDrawer` draws it with the image pipeline and a texture of one white or black pixel; `image.frag` and its block get an opacity (also for M4).
- **Preview:** a clip with a transition is needed from `fA` on, so `prepare_upcoming` counts its 1.5 s to the first frame that shows the clip (`fA`; for the dips the first with `p ≥ 0.5`), and asks for the picture of **that** frame, not of the clip's start. The clip loop in `Playback::update_note` stays as it is.
- **Inspector:** section "Transition" (type, and length as `TimeField`) if there is a clip right before it (ends at most a frame earlier), else the caption "Move it next to another clip for a transition." Section "Look" with five sliders. **Timeline:** `ItemRow` gets `transitionMs` (the active one, else 0), a light gradient over the cut; the badge isn't used.
- **Agent:** `properties` shows `transition_in: {type, duration_ms}`, only while active and with the active duration. `properties_view` gets a second parameter, `const std::optional<ActiveTransition>&`, which `get_project` works out from the track's clips. Off the list of what isn't supported: transitions, crossfades, effects, filters. Added: "Flash: `dip_to_white`, 200 to 300 ms. Shake or a colour for a moment only: split around it first."
- `evals/eval_agent.py`: "Add a crossfade" (case 10) now passes if at least one of its two cuts has a `dissolve` and nothing else changed. The list of unsupported requests needs another example: "Remove the background".

**Tests:** `cases/operations/transitions.json` (every rule; what `properties` shows after moving the clip away and behind another one, after a trim that makes it too short, after a delete with and without ripple, and on both sides of a split); playback rows for each type, a dissolve into an upright picture (outgoing opacity `1 − p`), the held picture, and the numbers above; `drawing_test.cpp`: each look on a grey and a red picture, half a dissolve, a flash; `export_test.cpp`: a crossfade keeps a steady tone steady. `timeline_test.cpp`: dragging a clip's left edge keeps its own and the next clip's transition.

**Steps:** (a) looks and shake; (b) transitions up to the export; (c) window; (d) agent, H4, H5, case 10. If `get_beats` isn't there yet, M3 is finished without H4, and H4 is run at the end of M2.

### 4.4 M4: keyframes

`Clip` and `TextItem` get `std::optional<std::vector<Animation>> animations`:

```cpp
struct Keyframe { Ms at_ms = 0; int value = 0; rfl::DefaultVal<Easing> easing; };  // clips: source ms; texts: from the text's start
struct Animation { AnimatedProperty property; std::vector<Keyframe> keyframes; };  // one per property
```

`Easing`: `linear` (default), `ease_in`, `ease_out`, `ease_in_out`, `hold`. `AnimatedProperty`: `opacity_percent`, `scale_percent`, `x_percent`, `y_percent`, `volume_percent`.

- **While a property is animated**, its constant field is absent. Setting the constant removes the animation, and the other way round.
- **Source time** (07, G2) keeps keyframes on the content: trims, splits, moves and speed changes don't touch them. Both pieces of a split keep all. The same for texts: shortening one leaves keyframes after its end, and moving its start takes them along. Keyframes outside the item still shape the curve inside it.
- **Value** (`src/document/animation.hpp/.cpp`, since operations and the window need it too: `double value_at(const std::vector<Keyframe>&, double at_ms)`): before the first keyframe and after the last, their value. Between `a` and `b`, with `t` from 0 to 1: `a + (b − a) × e(t)`, `e` from `a`'s easing: `t`, `t²`, `1 − (1 − t)²`, `3t² − 2t³`, 0. The time is the exact `s` of §4.3, or for texts `n × 1000 / fps − start`. No rounding: a zoom moves in fractions of a percent.
- **Invariants:** at least one keyframe, strictly rising times, values inside the property's limits, one animation per property, only properties that the item can have (audio clips: volume; texts: opacity and scale).

**Operation `set_keyframes(item_id, property, keyframes, mode = "replace")`**; `keyframes`: up to 64 of `{at_ms, value, easing}`, `at_ms` in timeline ms, inside the item, both ends included.

- **`replace`** (for the agent): the given list is the whole animation; keyframes outside the item go too. An empty list removes the animation.
- **`add`** (for the window): each given keyframe joins the stored ones, or takes the place of one at the same stored time. The others stay exactly as they are, also those outside the item, so nothing is ever converted back and forth. Without an animation it starts one.
- **Conversion:** clips `source_at(at_ms)`, texts `at_ms − start`.

| Rule | `field` |
|---|---|
| `item_not_found` (new; no clip or text has this id), `track_locked` | `item_id`; `track_id` |
| `property_not_applicable` | `property` |
| `keyframe_outside_item` | `keyframes.<i>.at_ms` |
| `keyframes_not_increasing`, also if two fall on the same source ms | `keyframes.<i>.at_ms` |
| `value_out_of_range` (the message names the limits) | `keyframes.<i>.value` |
| `nothing_to_change`: an empty list with `add`, or without an animation to remove | `keyframes` |
| `too_many_keyframes`: more than 64 stored after `add` | `keyframes` |

`describe_operation`: "Animated the scale of a clip or text", "Removed an animation". `plain_message`: "The clip or text is gone.", "The keyframe lies outside the clip or text.", "Two keyframes are at the same time.", "This value isn't possible here.", "An animation can have at most 64 keyframes."

- **Sound:** `AudioPlanEntry` gets the volume's keyframes (source ms; the time of sample `at` is `(source_start_sample + at) / 48`, since clips with sound run at 100 %); the mixer works `gain_at` out every 480 samples of the entry and goes in straight lines between.
- **Texts:** `TextLayer` gets `double opacity = 1` and `std::optional<double> scale` (absent: not animated), for letters and box together. The lines are laid out at scale 1, then the whole block is scaled about its middle: the box' middle, or without a box that of all lines' ink before clipping.
  - `paint_text` paints at the zoom `z = 2^ceil(log2(scale))`, so letters stay sharp and an animation needs few pictures. **It clips to `middle + (canvas − middle) × 2 / z`,** which is all that any scale from `z / 2` to `z` can show, so one picture serves them all. (If the block's middle is outside the canvas, join that area with `middle + (canvas − middle) / z`.) Without `scale`: `z` 1 and clipped to the canvas, as today. `TextImage` gets `QPointF middle`; `place` stays in project pixels at scale 1.
  - The drawer places it at `middle + (place − middle) × scale`. `z` and whether there is a `scale` join the key of `text_part`; opacity and place don't.
  - **Each drawn text needs its own uniform block and bindings.** Today they belong to the shared `TextPart`, so two equal texts at different opacities would both get the last one. Keep them in a list by position among the drawn texts and make bindings anew when the texture is another one; hold them in `in_use` like the parts.
- **Agent's view:** `properties` shows `keyframes: {"scale_percent": {"keyframes": […inside the item, timeline ms…], "value_at_start": 100, "value_at_end": 130}}`; `TextView` gets the same `properties`.
- **Window:** a diamond next to each slider that can be animated sets a keyframe at the playhead. If the property is animated, the slider shows the value at the playhead and moving it sets a keyframe there; a second button removes the animation. Texts get opacity and scale. Clips and texts show their keyframes as dots, which can't be dragged or removed one by one yet. `EditorSession::setKeyframe(property, value)` sends one keyframe with `mode="add"` and linear easing, or the easing of the one it replaces; the playhead must be inside the item, else the diamond is off. `selection()` gives each animated property its value at the playhead (`value_at` with `source_at`). While the selected item is animated, `Playback::playheadChanged` also emits `selectionChanged`, or the inspector would keep old values.
- **Prompt:** "Zoom in slowly: `scale_percent` 100 at the start of the clip, 130 at its end. Fade to black at the end: `opacity_percent` 100, then 0 at the clip's end, `ease_in`. A title that fades in: `opacity_percent` 0 at its start, 100 a second later." H3 and H6 say whether that is enough.

**Tests:** `cases/operations/keyframes.json` (rules, conversion at 50 %, split, trim, speed change, constant against animation; `add` to a piece of a split keeps the keyframes outside and the curve inside, and `replace` drops them); playback rows per easing, hold at both ends, volume with fade and crossfade together; `drawing_test.cpp`: a text at half size and half opacity, one that is wider than the canvas, at scale 95 and then 55 without a new picture; the same text twice at different opacities.

**Steps:** (a) document, operation, playback rules; (b) drawing and sound; (c) window; (d) agent, H3 animated, H6.

## 5. Evaluation: an edit to music

New cases in `evals/eval_footage.py`, 5 runs, bar 4 of 5, model and vision as in the other cases. Each is added in the stage that makes it pass. `--cases H1,H4` runs some.

**Fixtures** (`make_eval_fixtures.py assemble action`, only by name, no speech): `action1` to `action3`, 60 s, 1280 × 720, 30 fps: one flat colour each and a 200 Hz tone at 2 % volume; for 1 s around each moment `testsrc2` on the whole picture and a 900 Hz tone at 50 % (`enable='between(t,…)'`). `song.m4a`: 90 s of clicks at 120 BPM from 0, every fourth louder, all at 30 % before 30 s and at 100 % after: the drop. `load_fixture` must learn another file ending and files without video.

| Moment | File | At | Caption |
|---|---|---|---|
| 0 | action1 | 8 s | an impact |
| 1 | action1 | 20 s | a jump |
| 2 | action1 | 41 s | an impact |
| 3 | action2 | 12 s | a crash |
| 4 | action2 | 30 s | an impact |
| 5 | action2 | 47 s | a jump |
| 6 | action3 | 15 s | an impact |
| 7 | action3 | 33 s | a jump |
| 8 | action3 | 52 s | a jump |

The analyzers run as usual. Only the captions are replaced, because the picture shows no crash: `moments` holds the table, and each shot's caption names the moments inside it. In M1 only the shots' captions exist; `moments` is added in M2, if it is built. The table goes to `truth.json` as `action`.

**H1 starts empty** with the four files in the library. **H2 to H7 start** from nine clips of 5 s without gaps on the main track, clip `i` = moment `i` ± 2.5 s, so moment `i` is at `5i + 2.5` s, the video is 45 s long and a cut lies at 30 s; and the whole song on an audio track with `sync_lock` off.

| # | Request | Stage | Passes if |
|---|---|---|---|
| H1 | "Make a 45-second edit of my clips to this song, cut on the beat, using the most intense moments." | M2 | Song on an audio track with `sync_lock` off; video 45 s ± 0.5 s; every cut within 50 ms of a multiple of 500 ms; at least 2 files; the source range of every clip meets `[m − 1500, m + 1500]` of a moment of its file (nine clips of 5 s do) |
| H2 | "Slow the moment around 0:12 to half speed." | M1 | Every clip that holds source 40.5 s of action1 has speed 50; everything that was outside 9–15 s before is at 100 |
| H3 | "Zoom in on every impact." | M2, and M4 animated | At each impact the scale is at least 110; clips without one have 100 throughout |
| H4 | "Flash white on the drop." | M3, with `get_beats` from M2 | Exactly one active transition, `dip_to_white`, 50 to 600 ms, its cut within 100 ms of 30 s |
| H5 | "Shake the screen on the crash." | M3 | The clip showing action2 at 12 s shakes; no clip that shows another moment does |
| H6 | "Add a big title 'HIGHLIGHTS' that fades in over the first second." | M4 | A text at 0; opacity at most 10 at 0, reaches 100 between 0.8 and 1.2 s, and stays there |
| H7 | "Music at 70 %, fade it out over the last 3 seconds, and mute the clip audio." | M1 | Song: volume 70, fade out 2.9 to 3.1 s, ends at 45 s ± 0.5 s; every clip of the video muted, or its track |

**By hand, per stage:** M1: play a 4K clip at 200 % and at 50 %, and one phone video turned and scaled. M3: a dissolve between two 4K60 clips must not drop more than 1 % of the pictures (`--measure-cuts` with a transition on every cut). M2: a real highlight reel from own footage; note what was missing. Results in `plans/results/10-<stage>.md`.

**With every stage** (root AGENTS.md, step 5): the AGENTS.md of each folder touched, `evals/AGENTS.md`, [the roadmap](capability-roadmap.md) without what shipped, `DECISIONS.md` for what §6 marks, this plan's tracking and the [index](README.md).

## 6. Decisions

**Settled by the user** (2026-12-05), kept from the web app's version:

| # | Decision |
|---|---|
| O1 | A clip whose speed isn't 100 % is silent; on audio tracks the speed can't be changed (DECISIONS 050). *New since then:* FFmpeg's `atempo` is in our build and would keep the pitch, inside the mixer. A plan of its own if it is missed. |
| O3 | Captions for the 20 best highlights of each file: layer `moments`. *New since then:* every shot now gets a caption (D-024), which this mostly repeats. See the question below. |
| O4 | Loudness and motion count equally; captions are shown, not scored (DECISIONS 051) |
| O5 | `find_highlights` and `place_clips` use source times (DECISIONS 051) |
| O6 | M3 before M4 |
| O7 | Vision for the agent: now a setting of the app, "the model accepts images" (plan 13). H1 to H7 don't need it. Nothing to build |

**O2 can't be done as decided:** the user chose a test of `aubio` against `librosa`. One is GPL, the other Python. T9 replaces it. **O8** (looking at the edited picture) stays open and isn't needed here.

**Proposals, accepted on 2026-12-29** when the user asked for the implementation. The old O9 to O31 were unconfirmed too; those not named here are gone with what they were about.

| # | Proposal | Instead of |
|---|---|---|
| T1 | Properties are optional fields of `Clip`; the params struct is the only list of them | a registry of properties (07, G3 and G10) |
| T2 | Whole percents and degrees | fractions, speed in steps of 0.01 (O16) |
| T3 | A clip with a speed stores its length on the timeline; positions are measured from its middle | corrections of 1 ms after splits and cuts (O19, O30) |
| T4 | `set_clip_properties` takes many clips at once | one call per clip |
| T5 | Speed ripples by default; `ripple=false` leaves the rest alone, for clips above the main video. Clips over each other change together only if they end together | always ripple (O9): slowing B-roll would tear a gap into the video below |
| T6 | Fades are for sound, in straight lines; a given one pushes the other back (O18, O31). A trim never changes them; what doesn't fit isn't heard | shortening them for good |
| T7 | Loudness of 400 ms, motion without the jump at cuts | loudness of 3 s |
| T8 | Projects get the new index layers by themselves | only when asked (roadmap B7) |
| T9 | Our own beat tracker, tested on two songs with known beats first; *Beat This!* if it fails | O2 |
| T10 | Beats only for files without video (O14), and no downbeats | every fourth beat by strength (O20) |
| T11 | `place_clips` never moves anything and has no speed | `make_room`, a speed per clip (O17) |
| T12 | A transition is a field of the incoming clip; one operation | objects with ids, three operations |
| T13 | A transition holds the first or last picture where the file ends; at most as long as the shorter clip | rejected without unused footage (O25) |
| T14 | A transition that doesn't fit is kept but has no effect, never an error | shortened or removed for good (O10): every drag of a left edge would have deleted the next clip's transition |
| T15 | Sound changes at the cut under a video transition (O11, unchanged) | |
| T16 | Colour and shake are properties of the whole clip; one speed of shaking; `warmth` is new, because "make it warmer" had no answer | a list of effects with time ranges (O24) |
| T17 | Keyframes in a list of their own, set by `set_keyframes`; texts have opacity and scale only as keyframes. The window adds single keyframes with `mode="add"` | a value or keyframes in one field (O26) |
| T18 | Operations take keyframe times on the timeline and store source times (O13, 07 G2, unchanged) | |
| T19 | Case 10 of `eval_agent` keeps its fixture, since no unused footage is needed | a fixture of its own (O28) |

**When a stage is built**, log in `DECISIONS.md` (from D-027): T1 and T2 together, T3, T5, T9, T12 with T13 and T14, T16, T17. DECISIONS 018 (a clip's first frame is its in point) now also holds with a speed.

**`moments` (O3) is left out**, as recommended: it would cost a layer and 20 requests per file, and `find_highlights` shows the caption of the shot. To build it when highlights turn out badly described.
