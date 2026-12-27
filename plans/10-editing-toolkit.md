# 10: Editing toolkit (speed, framing, sound levels, transitions, looks, rhythm, highlights, keyframes)

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | needs-retest |
| reviewed_revision | not-recorded |
| review_evidence | None for this version. Nine rounds in December 2026 reviewed the version for the web app, without reports |
| blocked_by | The user confirms the proposals in §6 (T1 to T19) |
| next_action | Confirm §6, then goldfish-test M1 with this revision |

| Stage | Content | Status | Goldfish | Next action |
|---|---|---|---|---|
| M1 | Clip properties | draft | not-run | goldfish test |
| M2 | Rhythm and highlights | draft | not-run | after M1 |
| M3 | Transitions and looks | draft | not-run | after M1 |
| M4 | Keyframes | draft | not-run | after M3 |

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

**Done when** the cases H1 to H7 (§5) pass in at least 4 of 5 runs, and no older evaluation case that passed before gets worse than its bar.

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
5. **A transition belongs to the clip that comes in.** It is a field, not an object with an id. It moves, goes and is copied with its clip.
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
Ms source_at(const Clip&, Ms t);          // in + divide((t - start) * speed, 100)
/// Where source time `s` lies on the timeline. Only for s >= source_in_ms.
Ms timeline_at(const Clip&, Ms s);        // start + divide((s - in) * 100, speed)
/// The part of the clip from timeline time `from` to `to`; both inside it or at its edges.
Clip piece(const Clip&, Ms from, Ms to);
/// Changes the source range and keeps the speed.
void set_source_range(Clip&, Ms in, Ms out);
```

**Speed geometry.** `duration_ms(const Clip&)` in `timeline.hpp` returns `retime->duration_ms` if there is one, else `source_out_ms - source_in_ms`. Everything that uses `duration_ms` or `end_ms` is then right without a change.

- **Setting a speed** or a new source range: `duration_ms = divide((out - in) * 100, speed)`. A speed of 100 removes `retime` and the length is the source range again.
- **`piece`** keeps the speed; its length is exactly `to - from`; its new source edges are `source_at(from)` and `source_at(to)`, and an edge that doesn't change keeps its exact source time. If that leaves no source at all (only at 24 % or slower): `out = min(in + 1, clip.out)`, `in = out - 1`.
- **Invariants** (`invariants.cpp`): `source_out_ms > source_in_ms`; with `retime`, `speed_percent != 100` and `|duration_ms * speed - (out - in) * 100| <= 300 + speed`; no field that belongs to video tracks on an audio track's clip; `fade_in + fade_out <= duration`.

Checked on 2026-12-26 with 60,000 random clips, each split up to 25 times at 24 to 240 fps: no gap, no overlap, first and last source time unchanged, and the length stayed within that limit.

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
| `apply_operation` in `registry.cpp` | After `sort_items`, call the new `tidy(document)` (`src/operations/support/tidy.hpp/.cpp`): where the fades are longer than the clip, shorten `fade_out_ms` first, then `fade_in_ms`; 0 removes the field. |
| `read_tools.cpp` | `ClipView` gets `std::optional<rfl::Generic::Object> properties`: only fields that are set, under the names that `set_clip_properties` takes (`{"speed_percent": 50, "muted": true}`). Left out if empty, so existing answers don't change. Built by `properties_view(const Clip&)`, declared in `src/operations/support/properties_view.hpp`. |
| `src/timeline/drag.cpp` | **Right edge:** `out = in + floor((end - start) * speed / 100)`, limited as today. **Left edge:** `in = out - floor((clip end - new start) * speed / 100)`, limited as today; without ripple the clip then moves by *old length − new length*, so its right edge stays put. Rounding down means a drag never passes the edge it snaps to; it can stop up to 5 ms before it. |

`remove_ranges`, `make_room`, `ripple` and the overlap checks need nothing else, because they work in timeline time.

#### Operation `set_clip_properties`

`src/operations/edits/set_clip_properties.cpp`, with `edit_spec`:

- **Params:** `clip_ids` (1 to 500), and optionally `speed_percent` and every field of the table but `retime`, with the same limits. Limits are checked by the schema and give `params_invalid`.
- **Order:** checks first, for all clips; then each clip in the order of `clip_ids`. All or nothing. A repeated id counts once.
- **Speed always ripples** (O9): the start stays; items from the clip's old end on move by the change in length, through `ripple()` with the clip's track as the edited one. No choice.

| Rule | When | `field` |
|---|---|---|
| `clip_not_found`, `track_locked` | as elsewhere | `clip_ids.<i>`; `track_id` |
| `nothing_to_change` | no property given | null |
| `property_not_applicable` | a video property for a clip on an audio track; the message names both | the property |
| `speed_unsupported_on_audio` | `speed_percent` other than 100 on an audio track (O1) | `speed_percent` |
| `too_short` | the new length is under one frame | `speed_percent` |
| `ripple_blocked` | from `ripple()` | null |
| `fades_too_long` | the given fades don't fit into the clip at its new length. If only one is given, the other makes room and only the given one must fit | `fade_out_ms`, or `fade_in_ms` if only that is given |

**Description for the agent:** "Change how clips play and look: speed, volume, fades of the sound, size, place, rotation, opacity. Give every clip that should get the same values in one call. A clip whose speed isn't 100 is silent. Changing the speed moves everything after the clip. To change only a part of a clip, split it first."

Also in this step: `specs.hpp`, `registry.cpp`, `CMakeLists.txt`; `describe_operation` ("Changed the speed of a clip to 50 %", "Changed volume and fade out of 9 clips"); `plain_message` for the new rules ("Speed works only for clips on video tracks.", "The fades are longer than the clip.", "That doesn't fit this kind of clip.").

#### Playback rules

`src/playback/scene.hpp`: `VideoLayer.rect` becomes `Placement place`, and so does `LayerPicture.rect` (`src/engine/preview.hpp`).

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
`divide(max(0, source_in × fps × 100 + (n − f0) × 1000 × sc) × rate.num, 1000 × fps × 100 × rate.den)`, limited to the file's frames. Example: 30 fps file, 60 fps project, 50 %, `n − f0 = 10`: 2.5, so frame 3.

**`audio_plan`:** `is_silent` clips get no entry. `AudioPlanEntry` gets `double gain = 1` (`volume_percent / 100`), `std::int64_t fade_in_samples = 0, fade_out_samples = 0` (ms × 48), and a pure function that the mixer calls:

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
- **Preview** (`preview.cpp`): `want(us, …)` looks ahead by `kAheadUs × speed / 100`, because the file runs faster than the clock. A fast 4K clip may still fall behind; then the nearest picture is shown, as today, and the export is exact.
- **Export** (`ExactPictures::get`): passes `place` on. `video_item.cpp` and the tests that build a `LayerPicture` use `placed(...)`.

#### Footage on the timeline

- `src/footage/footage.cpp`: `clip_range` and the clip's words use `timeline_at`. Clips with a speed other than 100 give no words and no silences, because nobody hears them; shots stay. Muted clips keep theirs: "where I say …" may still be meant.
- `src/footage/search.cpp`: `on_timeline` with `timeline_at`.
- `src/footage/edit_issues.cpp`: `timeline_at` for `cut_in_word`; no `cut_in_word` for `is_silent` clips; `goes_on` also needs equal speed, and allows 1 ms between the source times.
- `src/agent/tools/frame_tools.cpp`: `source_at`.

#### Window

- **Inspector:** the slider for the font size becomes a control of its own, `controls/ValueSlider.qml` (label, `from`, `to`, `stepSize`, `value`, unit, signal `committed(value)`, one edit when it is let go). A clip gets three sections. **Speed:** 10 to 400 in the slider, any allowed value in a number field next to it; hidden on audio tracks; the caption "Silent at speeds other than 100 %" if it isn't 100. **Sound:** volume 0 to 200 in the slider, field to 400; mute; fade in and out as `TimeField`. **Picture** (video tracks): fit as `Segmented`, scale 10 to 400 with a field to 1000, x, y, rotation −180 to 180, opacity. Each section has "Reset".
- **`EditorSession`:** `changeClip(const QVariantMap& changes)` sends `set_clip_properties` for the selected clip, as `changeText` does. `selection()` gives every property with its default filled in, and `trackKind`.
- **Timeline:** `ItemRow` gets `badge`, shown at the end of `detail`: `50 %` for a speed, `muted`, or both.
- Nothing can be dragged on the preview yet.

#### Agent

- Prompt (`system_v4.md`): the source position becomes `source_in_ms + (T − timeline_start_ms) × speed_percent / 100`, "speed_percent is 100 unless the clip's properties say otherwise". For a part of a clip with a speed, use `split_clip` and `remove_ranges`, not `trim_clip`.
- Take "speed changes, volume, resizing" off the list of what isn't supported (line 15); "cropping" stays in it. Add: "Part of a clip: split around it, then set the property on the new piece. Picture-in-picture: a clip on a video track above, scale_percent about 30, x_percent and y_percent 35 for a corner. Fades of `set_clip_properties` are for sound only. To lower or mute all clips, give all their ids in one call, or mute the track."

#### Tests

- `tests/cases/operations/properties.json`: every rule of the table; the speed examples above; a split and a cut of a clip with speed and fades; a trim that keeps the speed; a speed change that moves text and is blocked by a sync-locked clip. `operation_cases_test.cpp` reads an optional `expect.properties`: clip id to the exact `properties` of `get_project`.
- `tests/cases/playback/`: rows with speed, `is_silent` clips, and gains at given samples (volume 50 with a fade in of 500 ms: 0.25 at sample 12000). A new file `placement.json` with the examples and one row per `fit`.
- `drawing_test.cpp`: a clip at half opacity over another; scaled, moved and turned by 90°; `cover`. `preview_test.cpp` and `export_test.cpp`: a clip at 200 % shows the right frame numbers. `timeline_test.cpp`: dragging both edges of a clip at 50 % and 300 %. `app_test.cpp`: `changeClip`, undo.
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
| `loudness` (`analysis/loudness.*`) | files with sound | `run_filters(audio, "ebur128=metadata=1")`: a frame each 100 ms. Window `i` is `lavfi.r128.M` of frame `i + 2` (it covers the 400 ms around the window); the last ones repeat the last value; below −70 counts as −70. `whole_db10` is the last `lavfi.r128.I`. **Not** the short-term value `S`: it averages 3 s and can't place a moment. |
| `motion` (`analysis/motion.*`) | files with video | `run_filters(video, "fps=10,scale=160:-2,format=gray,scdet=threshold=100")`: `lavfi.scd.mafd` (0 to 100) × 100, rounded. Then the median of each window and its two neighbours, which removes the jump at a hard cut. |
| `beats` (`analysis/beats.*`) | files with sound and **without** video (O14); others `skipped`, "not a music file" | see below |
| `moments` (`analysis/captions.*`) | files with video, with a vision model | O3: one caption for each of the file's 20 best highlights (below), from frames at −500, 0 and +500 ms, limited to the file |

Time for the hour-long test file with the `ffmpeg` tool: 7 s for motion, 5 s for loudness.

**`analyze`:** `loudness` and, for audio-only files, `beats` run first in the lane of the shots; `motion` runs after the shots and before the captions; `moments` last. The transcript's lane isn't touched, so its first words come as early as now. All are whole or nothing, except `moments`, which goes on where it stopped. A file that has neither loudness nor motion gets no moments: `skipped`, "nothing to go by".

**Captions:** the workers, retries and the giving-up in `caption_shots` move into one function that both layers use: a list of frame times per caption, and a prompt. The prompt for moments: "These are 3 frames, half a second apart, from a video. In one sentence of at most 15 words, say what happens. No preamble."

**Existing projects** get the new layers by themselves the next time they are open: `has_work` counts them, the vision ones only with a key. `LayerName`, `describe` in `indexer.cpp`, `describe_index` in `models.cpp` and `run_analyze_command` learn the new names. The footage log, `TimelineFootage::pending` and the library summary ignore them.

**Beats.** The method of Ellis (2007), as in `librosa` (ISC licence), written new. Sound from `read_sound_parts` (16 kHz, mono), one part after the other; the tail of a part is kept for the next.

1. **Onsets:** a frame every 160 samples, 512 samples long, centred, Hann window, `av_tx` (`AV_TX_FLOAT_RDFT`, `libavutil/tx.h`). 40 triangular mel bands from 30 to 8000 Hz (`2595 log10(1 + f / 700)`) over the magnitudes; `log(1 + x)`; `onset[t]` is the mean over the bands of the rise since the frame before, falls counting as 0.
2. **Tempo:** the autocorrelation of `onset − mean` at lags `l` from 30 to 120 frames, times `exp(−0.5 log2(l / 50)²)`. The best lag is the period `P`; `bpm = round(6000 / P)`.
3. **Beats:** divide `onset` by its standard deviation and smooth it with `exp(−0.5 (32 k / P)²)`, `|k| ≤ P`, to get `local`. For each frame, `score[t] = local[t] + max(0, best)`, where `best` is the maximum of `score[t − d] − 100 ln(d / P)²` for `d` from `round(P / 2)` to `2 P`; remember `d` if `best > 0`. Start at the best score of the last `2 P` frames and walk back.
4. **Strength:** the highest `onset` within 3 frames of the beat, in percent of the file's highest. Beats under 5 are dropped. No sound, or `onset` all 0: no beats, `bpm` 0.

A prototype found 99 to 100 % of the beats within 10 ms on seven generated drum loops from 90 to 140 BPM. At 174 BPM it took every second beat, and at 68 every half beat, which every tracker of this kind does.

**First step of M2, before anything else is built on it (O2, changed):** `analysis/beats.*`, then three real songs that may be used freely, beats tapped by hand for 60 s each. **Pass:** at least 90 % of the beats found lie within 50 ms of a tapped beat or of the middle between two, for at least two songs. Results go to `plans/results/10-beats.md`. **If it fails:** stop and decide on *Beat This!* with the user; the rest of M2 without `beats`, `get_beats` and H1 can go on.

**No downbeats** (replaces O20). The strongest beat is mostly the snare on 2 and 4, so the old rule would name the wrong one.

#### Highlights

`src/footage/highlights.hpp/.cpp`, pure; `analysis` and `agent` may both use `footage`.

- **Level** (O4): `loudness` and `motion` are each stretched from their own 10th to 99th percentile (nearest rank) to 0–1; below 0 is 0, above 2 is 2, so that in a long file the few best still differ. If the two percentiles are less than 10 (1 LU) or 10 (0.1 %) apart, all are 0. `score = (L + M) / 2`, then the mean of the window and two on each side (fewer at the ends). Without one of the layers its part is 0.
- **Peaks:** the highest score first, the earlier one if equal, skipping windows less than `min_gap_ms` after or before a chosen one, and score 0. A peak's time is its window's middle.

```cpp
struct Highlight { std::string asset_id; Ms at_ms = 0, source_in_ms = 0, source_out_ms = 0; double score = 0; };
std::vector<Highlight> find_highlights(const AssetInfo&, const FootageLayers&, Ms min_gap_ms, std::size_t limit);
```

#### Agent tools

`src/agent/tools/music_tools.cpp` and `highlight_tools.cpp`, declared in `perception_specs.hpp`, added at the end of `perception.cpp`.

**`get_beats(start_ms?, end_ms?)`**: beats of the clips on audio tracks in `[start, end)`, default the whole project. Answer: `clips` (`clip_id`, `bpm`), `beats` (`at_ms`, `clip_id`, `strength`, `loudness`), `biggest_rises`, `missing` (`clip_id`, `reason`: `not indexed yet`, `not a music file`, `muted`, `unknown: indexing failed`), and `truncated_at_ms` after 400 beats. `loudness` is the mean of the windows from 1.5 s before to 1.5 s after, in LUFS, null without the layer. `biggest_rises`: the three beats where the mean of the 3 s after is most above that of the 3 s before, at least 3 LU, best first, at least 5 s apart: that is "the drop".

**`find_highlights(asset_ids?, min_gap_ms = 2000, limit = 20)`**: over the library's files with video, or those given; `limit` to 50, `min_gap_ms` 0 to 60000. The best of all files together, each with `asset_id`, `filename`, `at_ms`, `source_in_ms` and `source_out_ms` (1.5 s on each side, limited to the file), `score` (two decimals), `caption` (a `moments` caption within 1.5 s, else the caption of the shot there, else null) and `on_timeline`, as in `search_footage`. `not_indexed_yet` lists files where `loudness` or `motion` is still pending; they are left out. Rules: `asset_not_found`, `asset_has_no_video`, field `asset_ids.<i>`.

#### Operation `place_clips`

`place_clips(clips, track_id?, new_track?)` with `clips`: 1 to 200 of `{asset_id, source_in_ms, source_out_ms, timeline_start_ms}`. Without a track: the main track. `new_track` as in `add_clip` (`NewClipTrack`, `check_one_destination`).

- Nothing moves. Each clip follows the rules of `add_clip` (move them from `add_clip.cpp` to `support/placement`, both use them): file kind, source range, shortest length, `overlap` with what is there. Two new clips that overlap: `clips_overlap`, on the later one in time.
- Fields: `clips.<i>.<name>`. Ids are asked for and returned in the order given, a new track's first.

**Prompt:** `place_clips` and `find_highlights` join the list of tools with source times. A section "Editing to music": put the song on a new audio track with `sync_lock=false`; `get_beats`; `find_highlights`; give each clip a length of whole beats, shorter where the loudness is high; start and end every clip exactly at a beat's `at_ms`; one `place_clips`, on the main track if it is empty, else on a new video track; trim the song to the end of the video. "Beats are only known for audio files, not for videos."

#### Tests

- `analysis_test.cpp`, with files made by `ffmpeg` and committed to `tests/fixtures/media/` (each under 100 KB): clicks at 120 BPM, louder in the second half (beats within 20 ms, `bpm` 120); a tone of 1 s in quiet (loudness places it within 200 ms); a moving picture between still ones with a hard cut (motion there, none at the cut). `moments` with the scripted model, stopped and continued.
- `footage_test.cpp`: percentiles, ties, gaps, a missing layer, a flat file. `project_test.cpp`: an index stored without the new layers loads with the old ones.
- `cases/operations/place_clips.json`; `agent_test.cpp`: both tools, missing layers, truncation.
- `evals`: `support/footage.py`, `layers_json` and `build_index` know the new layers; delete the cached indexes.

**Steps:** (a) `beats` and its test on songs; (b) `loudness`, `motion`, highlights; (c) `place_clips`; (d) both tools and the prompt; (e) `moments`; (f) cases H1, H3.

### 4.3 M3: transitions and looks

#### Transitions

`Clip` gets `std::optional<TransitionIn> transition_in`, described as "How this clip follows the one before it": `{type: "dissolve" | "dip_to_black" | "dip_to_white" | "crossfade", duration_ms}`.

`src/document/transitions.hpp/.cpp`:

- **Neighbours:** the clip before it on the track ends at most one frame (`min_duration_ms`) earlier.
- **Longest:** the shorter of the two clips' lengths. Each side then takes at most half a clip, so two transitions never meet.
- **Shortest:** `2 × min_duration_ms`, which is at least two frames.
- **Window:** with `h = duration_ms / 2` (whole number) and `cut` the clip's start, from `project_frame(cut − h)` to `project_frame(cut + h)`: frames `fA` to `fB`, without `fB`. Progress of frame `n`: `p = (n − fA + 1) / (fB − fA + 1)`.

During the window both clips are shown: `source_frame` simply goes on before the start and after the end. **Where a file has nothing more, it holds its first or last picture**, which `source_frame` does already. No unused footage is needed.

| Type | Tracks | What is drawn |
|---|---|---|
| `dissolve` | video | the outgoing clip as it is, over it the incoming one with opacity × `p` |
| `dip_to_black`, `dip_to_white` | video | the outgoing clip for `p < 0.5`, else the incoming one; over it a `SolidLayer {bool white; double opacity;}` on the whole canvas with `2p`, or `2 − 2p` from 0.5 on |
| `crossfade` | audio | the two sounds overlap in the window; one falls to 0 while the other rises, in straight lines |

Example at 30 fps: cut at 5000, 500 ms: `fA` 143, `fB` 158; frame 143 has `p` 1/16, frame 150 has 0.5.

**Sound under a video transition** still changes at the cut (O11). For `crossfade`, `audio_plan` extends both entries to `sample(cut − h)` and `sample(cut + h)`, the incoming one's `source_start_sample` going back by as much (before 0: `SoundReader` gives silence), and sets the new `crossfade_in_samples` and `crossfade_out_samples`, two more factors in `gain_at`. A clip's own fades are counted from the extended edges. If one side is silent, the other is still extended.

**Upkeep:** `tidy` also goes through each track in time order: a `transition_in` without a neighbour is removed; one that is too long is shortened to the longest allowed, or removed if that is under the shortest. An operation never fails because of a transition (O10). Where one clip becomes two, the right piece has no `transition_in`. A clip that gets another neighbour keeps its transition: it is how this clip comes in.

**Operation `set_transition(clip_ids, type, duration_ms = 500)`**; `type` also `none`. `clip_ids`: 1 to 500 clips **that come in**, so one call can do all cuts. Rules: `clip_not_found`, `track_locked`, `no_clip_before` (`clip_ids.<i>`), `transition_kind_mismatch` (`type`: `crossfade` only on audio tracks, the others only on video tracks; the message names the right one), `transition_too_long` and `transition_too_short` (`duration_ms`; the message names the limit). The description says: "A crossfade between video clips is a dissolve."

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
- **Preview:** a clip with a transition is needed from `fA` on, so `prepare_upcoming` opens it 1.5 s before that. The clip loop in `Playback::update_note` stays as it is.
- **Inspector:** section "Transition" (type, and length as `TimeField`) if there is a clip right before it, else the caption "Move it next to another clip for a transition." Section "Look" with five sliders. **Timeline:** `ItemRow` gets `transitionMs`, a lighter wedge over the cut; the badge isn't used.
- **Agent:** `properties` shows `transition_in: {type, duration_ms}`. Off the list of what isn't supported: transitions, crossfades, effects, filters. Added: "Flash: `dip_to_white`, 200 to 300 ms. Shake or a colour for a moment only: split around it first."
- `evals/eval_agent.py`: "Add a crossfade" (case 10) now passes if at least one of its two cuts has a `dissolve` and nothing else changed. The list of unsupported requests needs another example: "Remove the background".

**Tests:** `cases/operations/transitions.json` (every rule; what tidy does after a move, a trim, a delete with and without ripple, a split on both sides); playback rows for each type, the held picture, and the numbers above; `drawing_test.cpp`: each look on a grey and a red picture, half a dissolve, a flash; `export_test.cpp`: a crossfade keeps a steady tone steady.

**Steps:** (a) looks and shake; (b) transitions up to the export; (c) window; (d) agent, H4, H5, case 10.

### 4.4 M4: keyframes

`Clip` and `TextItem` get `std::optional<std::vector<Animation>> animations`:

```cpp
struct Keyframe { Ms at_ms = 0; int value = 0; rfl::DefaultVal<Easing> easing; };  // clips: source ms; texts: from the text's start
struct Animation { AnimatedProperty property; std::vector<Keyframe> keyframes; };  // one per property
```

`Easing`: `linear` (default), `ease_in`, `ease_out`, `ease_in_out`, `hold`. `AnimatedProperty`: `opacity_percent`, `scale_percent`, `x_percent`, `y_percent`, `volume_percent`.

- **While a property is animated**, its constant field is absent. Setting the constant removes the animation, and the other way round.
- **Source time** (07, G2) keeps keyframes on the content: trims, splits, moves and speed changes don't touch them. Both pieces of a split keep all.
- **Value** (`src/playback/animation.hpp/.cpp`): before the first keyframe and after the last, their value. Between `a` and `b`, with `t` from 0 to 1: `a + (b − a) × e(t)`, `e` from `a`'s easing: `t`, `t²`, `1 − (1 − t)²`, `3t² − 2t³`, 0. The time is the exact `s` of §4.3, or for texts `n × 1000 / fps − start`. No rounding: a zoom moves in fractions of a percent.
- **Invariants:** at least one keyframe, strictly rising times, values inside the property's limits, one animation per property, only properties that the item can have (audio clips: volume; texts: opacity and scale).

**Operation `set_keyframes(item_id, property, keyframes)`**: replaces that property's keyframes; an empty list removes them. `keyframes`: up to 64 of `{at_ms, value, easing}`, `at_ms` in timeline ms, inside the item, both ends included.

| Rule | `field` |
|---|---|
| `item_not_found` (new; no clip or text has this id), `track_locked` | `item_id`; `track_id` |
| `property_not_applicable` | `property` |
| `keyframe_outside_item` | `keyframes.<i>.at_ms` |
| `keyframes_not_increasing`, also if two fall on the same source ms | `keyframes.<i>.at_ms` |
| `value_out_of_range` (the message names the limits) | `keyframes.<i>.value` |

- **Sound:** `AudioPlanEntry` gets the volume's keyframes; the mixer works `gain_at` out every 480 samples of the entry and goes in straight lines between.
- **Texts:** `TextLayer` gets `opacity` and `scale`, for letters and box together. The scale is about the middle of the text's block, not of the canvas. `paint_text` gets a zoom: it paints at `2^ceil(log2(scale))` of the size, so letters stay sharp and an animation needs few pictures, and it clips to the canvas divided by the scale, so that nothing is missing when it shrinks. That size joins the key of `text_part`; opacity and place don't.
- **Agent's view:** `properties` shows `keyframes: {"scale_percent": {"keyframes": […inside the item, timeline ms…], "value_at_start": 100, "value_at_end": 130}}`; `TextView` gets the same `properties`.
- **Window:** a diamond next to each slider that can be animated sets a keyframe at the playhead. If the property is animated, the slider shows the value at the playhead and moving it sets a keyframe there; a second button removes the animation. Texts get opacity and scale. Clips and texts show their keyframes as dots, which can't be dragged yet. `EditorSession::setKeyframe(property, value)` builds the whole list from the stored one.
- **Prompt:** "Zoom in slowly: `scale_percent` 100 at the start of the clip, 130 at its end. Fade to black at the end: `opacity_percent` 100, then 0 at the clip's end, `ease_in`. A title that fades in: `opacity_percent` 0 at its start, 100 a second later." H3 and H6 say whether that is enough.

**Tests:** `cases/operations/keyframes.json` (rules, conversion at 50 %, split, trim, speed change, constant against animation); playback rows per easing, hold at both ends, volume with fade and crossfade together; `drawing_test.cpp`: a text at half size and half opacity, one that is wider than the canvas at half size.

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

The analyzers run as usual. Only the captions are replaced, because the picture shows no crash: `moments` holds the table, and each shot's caption names the moments inside it. The table goes to `truth.json` as `action`.

**H1 starts empty** with the four files in the library. **H2 to H7 start** from nine clips of 5 s without gaps on the main track, clip `i` = moment `i` ± 2.5 s, so moment `i` is at `5i + 2.5` s, the video is 45 s long and a cut lies at 30 s; and the whole song on an audio track with `sync_lock` off.

| # | Request | Stage | Passes if |
|---|---|---|---|
| H1 | "Make a 45-second edit of my clips to this song, cut on the beat, using the most intense moments." | M2 | Song on an audio track with `sync_lock` off; video 45 s ± 0.5 s; every cut within 50 ms of a multiple of 500 ms; at least 2 files; the source range of every clip meets `[m − 1500, m + 1500]` of a moment of its file |
| H2 | "Slow the moment around 0:12 to half speed." | M1 | Every clip that holds source 40.5 s of action1 has speed 50; everything that was outside 9–15 s before is at 100 |
| H3 | "Zoom in on every impact." | M2, and M4 animated | At each impact the scale is at least 110; clips without one have 100 throughout |
| H4 | "Flash white on the drop." | M3 | Exactly one transition, `dip_to_white`, 50 to 600 ms, its cut within 100 ms of 30 s |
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

**Proposals, not confirmed by the user.** The old O9 to O31 were unconfirmed too; those not named here are gone with what they were about.

| # | Proposal | Instead of |
|---|---|---|
| T1 | Properties are optional fields of `Clip`; the params struct is the only list of them | a registry of properties (07, G3 and G10) |
| T2 | Whole percents and degrees | fractions, speed in steps of 0.01 (O16) |
| T3 | A clip with a speed stores its length on the timeline | corrections of 1 ms after splits and cuts (O19, O30) |
| T4 | `set_clip_properties` takes many clips at once | one call per clip |
| T5 | Speed always ripples (O9, unchanged) | a choice |
| T6 | Fades are for sound, in straight lines; a given one pushes the other back (O18, O31) | |
| T7 | Loudness of 400 ms, motion without the jump at cuts | loudness of 3 s |
| T8 | Projects get the new index layers by themselves | only when asked (roadmap B7) |
| T9 | Our own beat tracker, tested on three songs first; *Beat This!* if it fails | O2 |
| T10 | Beats only for files without video (O14), and no downbeats | every fourth beat by strength (O20) |
| T11 | `place_clips` never moves anything and has no speed | `make_room`, a speed per clip (O17) |
| T12 | A transition is a field of the incoming clip; one operation | objects with ids, three operations |
| T13 | A transition holds the first or last picture where the file ends; at most as long as the shorter clip | rejected without unused footage (O25) |
| T14 | Broken transitions are shortened or removed, never an error (O10, unchanged) | |
| T15 | Sound changes at the cut under a video transition (O11, unchanged) | |
| T16 | Colour and shake are properties of the whole clip; one speed of shaking; `warmth` is new, because "make it warmer" had no answer | a list of effects with time ranges (O24) |
| T17 | Keyframes in a list of their own, set by `set_keyframes`; texts have opacity and scale only as keyframes | a value or keyframes in one field (O26) |
| T18 | Operations take keyframe times on the timeline and store source times (O13, 07 G2, unchanged) | |
| T19 | Case 10 of `eval_agent` keeps its fixture, since no unused footage is needed | a fixture of its own (O28) |

**When a stage is built**, log in `DECISIONS.md` (from D-027): T1 and T2 together, T3, T9, T12 with T13, T16, T17. DECISIONS 018 (a clip's first frame is its in point) now also holds with a speed.

**One question for the user:** keep `moments` (O3)? Leaving it out saves a layer and 20 requests per file; `find_highlights` would show the caption of the shot, up to 10 s long. It is step (e) of M2, and nothing else depends on it. *Recommendation:* leave it out until highlights turn out badly described.
