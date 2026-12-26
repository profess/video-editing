# 10: Editing toolkit (speed, transforms, transitions, effects, keyframes, rhythm and highlights)

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | draft |
| goldfish | needs-retest |
| reviewed_revision | not-recorded |
| review_evidence | Legacy review history is described below; no reviewed revision or standalone goldfish report is recorded. |
| blocked_by | O9–O31 await confirmation. |
| next_action | Confirm O9–O31, then establish the current reviewed revision. |

**Status: DRAFT, 2026-12-05.** O1–O7 settled by the user (§6, DECISIONS 050–052). O9–O18 are recommendations added while fixing goldfish round 1, marked *(rec.)*; O8 is open and blocks nothing. O19–O23 were added while fixing goldfish round 2, O24–O27 while fixing round 3, O28–O29 while fixing round 4, O30 while fixing round 5 (extended in round 6), O31 while fixing round 6. Goldfish rounds 1–9 done: round 9 found no blocking issues (all phases ready with nits); its useful nits are folded in. Ready to implement once O9–O31 are confirmed.

**Written for the web app.** Plan 18 removed it. The goals, operations and rules still count; everything about Python, TypeScript, HTTP and the compositor must be designed again for the Mac app before this plan can be ready.

**Builds on:** [07-foundations.md](https://github.com/profess/video-editing/blob/web-final/plans/07-foundations.md) phases B (clip properties), C (keyframes), D (effects and transitions) and E (analysis layers). This plan implements subsets of those phases in an order chosen for editing value, and adds three pieces of its own: the `place_clips` batch operation, highlight perception, and edit-to-music prompt guidance. Field names, registries and rules come from 07 §3–§5 unless this plan says otherwise.

## 1. Problem

The agent can trim, split, move, delete, cut ranges, add text and manage tracks. It cannot change how a clip plays or looks, join clips with anything but a hard cut, animate anything, or find moments in footage that has no speech. That rules out whole families of common edits:

| Family | Example requests | Missing |
|---|---|---|
| Timing | "Half speed on the jump", "2× the walking part" | Clip `speed` |
| Framing | "Zoom in on her face", "put the facecam in the corner" | Clip transform (`scale`, `x`, `y`, `rotation`), `fit`, `opacity` |
| Audio mix | "Music at 40 %, fade it out at the end, mute the clip sound" | Clip `volume`, `muted`, audio fades |
| Joins | "Dissolve between the scenes", "flash white on each cut" | Transitions |
| Looks and motion | "Make it warmer", "shake on the impact" | Effects |
| Animation | "Slow zoom out at the end", "title that fades in" | Keyframes |
| Edit to music | "Cut these clips to the beat of the song" | Beat times; placing many clips in one step |
| Find the good parts | "Make a highlight reel of the action" | A signal for activity in footage without speech (gameplay, sports, action cams) |

**Motivating use case.** Music-driven highlight edits (gameplay montages, sports or travel reels, short-form recaps) need almost every row above at once, so they are the end-to-end test of this plan (§4.6). Nothing in the design is specific to one kind of footage or one game.

## 2. Technical plan

Four phases, each shippable. The **order rule** of 07 §9 holds: a property, effect or transition lands in the Python registry, the compositor (`sceneAt`/`audioPlan`/`draw`), the inspector and the agent **in the same phase**, or not at all; the capability contract test enforces it.

| Phase | Scope | Unlocks |
|---|---|---|
| **M1. Clip properties** (07 phase B subset) | Property registry; `set_clip_properties` (constants); `speed`, `volume`, `muted`, `fade_in_ms`, `fade_out_ms`, `opacity`, `transform.x/y/scale/rotation`, `fit`; speed geometry everywhere | Speed changes, static zoom and picture-in-picture, mixing |
| **M2. Rhythm and highlights** (07 phase E subset + new) | Analysis layers `loudness`, `motion`, `beats`, `dense_captions`; tools `get_beats`, `find_highlights`; operation `place_clips`; edit-to-music guidance | Cutting to music; highlight selection from raw footage |
| **M3. Transitions and effects** (07 phase D subset) | Registries; transitions `dissolve`, `dip_to_black`, `dip_to_white`, `crossfade` (audio); effects `color_adjust`, `shake`; transition upkeep after edits | Dissolves, flashes, audio crossfades, looks, shake |
| **M4. Keyframes** (07 phase C subset) | `Animated` values for `transform.x/y/scale`, `opacity`, `volume`; text `opacity` and `scale` | Animated zoom, Ken Burns, fades in and out, volume automation |

**Cross-cutting rule (O13):** every **time an operation takes as input is timeline ms**, including keyframe times and effect time ranges; operations convert to the stored time base (source ms for clips, item-relative ms for text, 07 G2). New inputs never ask the agent for source time. Two places take source time: the existing `trim_clip` (`source_in_ms`/`source_out_ms`) and the new `find_highlights`/`place_clips` pair (§4.2, DECISIONS 051).

## 3. Alternatives

| Alternative | Why not |
|---|---|
| One `make_montage(song, clips, length)` operation | Opaque: the user can't see or adjust the choices, and the agent stops planning (root rule 3). `place_clips` is the middle ground: one validated batch the agent fills in. |
| Per-property operations (`set_speed`, `set_volume`, `transform_clip`, `fade`, as listed in `backend/AGENTS.md`'s catalog) | 07 G3: one registry-validated `set_clip_properties` scales to new properties without new operations. The catalog entries are superseded (§4.7). |
| Speed ramps (time-remap curves) | 07 G20 keeps them out of v2. A ramp is approximated by splitting into 2–4 constant-speed pieces. |
| Shake as keyframes | Dozens of keyframes per second. A procedural `shake` effect is one item with `intensity` and `frequency_hz`. |
| A trained detector for "good moments" (per game or sport) | Footage-specific and heavy. Loudness, motion and captions at peaks are general; `view_frames` confirms when vision is on. |
| A `get_loudness` timeline tool | Needs a defined mix of all sounding clips, and its only use was "the loud part of the song", which per-beat loudness in `get_beats` answers. Dropped in round 1 (O15). |

## 4. Detailed implementation

### 4.1 M1: clip properties

Adds the 07 §3 `MediaClip`/`VideoClip` fields of the M1 row. All are additive under G17 (defaults reproduce today's output, no schema bump, no `PROPOSAL_FORMAT` bump).

**Registry and API.** `domain/properties.py` holds one `PropertySpec` per property: `name` (dotted, e.g. `transform.scale`), `applies_to` (subset of `video_clip`, `audio_clip`, `text`), `type` (`float`, `int_ms`, `bool`, `enum`), `min`, `max`, `step` (floats only), `default`, `unit`, `animatable`, `enum_values` (enums only), `description`.

| Property | Applies to | Type | Range / values | Animatable (M4) |
|---|---|---|---|---|
| `speed` | video_clip, audio_clip | float | 0.1–16, step 0.01 | no |
| `volume` | video_clip, audio_clip | float | 0–4 (1 = unchanged); `step` is null for every float except `speed` | yes |
| `muted` | video_clip, audio_clip | bool | | no |
| `fade_in_ms`, `fade_out_ms` | video_clip, audio_clip | int_ms | ≥ 0; the upper bound is the clip's duration, checked by `fades_exceed_clip` (`max: null` in the spec) | no |
| `opacity` | video_clip | float | 0–1 | yes |
| `transform.x`, `transform.y` | video_clip | float | −1–1 (fraction of canvas width / height; 0 = centred) | yes |
| `transform.scale` | video_clip | float | 0.1–10 (1 = fitted size) | yes |
| `transform.rotation` | video_clip | float | −360–360 degrees, clockwise | no in this plan |
| `fit` | video_clip | enum | `contain`, `cover`, `stretch` | no |

`GET /capabilities` changes `properties` from `list[str]` to `list[PropertySpecOut]` (all fields above). `compositor/src/capabilities.json` stores the full objects; the contract test still compares only the **set of names** against `registry.ts`. Regenerate `schema.d.ts` (`npm run gen:api -w frontend`) and `capabilities.json` (`npm run gen:capabilities -w @editor/compositor`) in the same change.

**Operation.** `operations/set_clip_properties.py`: `clip_id`, `properties: dict[str, float | int | bool | str]`. Each entry is validated against its spec (the `step` check allows float error: `abs(v × 100 − round(v × 100)) < 1e-6`). Rule codes (field path `properties.<name>`): `unknown_property`, `property_not_applicable`, `property_type` (JSON booleans are rejected for numeric properties), `property_out_of_range`, `property_step`, `speed_unsupported_on_audio` (O1), `fades_exceed_clip` (O31: when a call gives **both** fades they must fit the clip's final timeline duration `D`, else `fades_exceed_clip`; when it gives **exactly one**, that one must be ≤ `D` and the other is set to `min(other, max(0, D − given))`; when it gives **neither**, e.g. a speed change, the generic clamp below applies, `fade_out` first), plus the existing lock and minimum-duration checks. All entries apply together or none do; an empty `properties` is rejected (`params_invalid`).

**Speed geometry (one definition, used everywhere).** Let `sc = round(speed × 100)` (exact, because of `step`) and `rhu(a, b)` the half-up integer division already used by the compositor (`roundHalfUp` in `compositor/src/round.ts`; add the same function to `domain/` if Python lacks one).

- Timeline duration: `D = rhu((source_out − source_in) × 100, sc)`.
- Timeline → source inside a clip: `src(t) = source_in + rhu((t − timeline_start) × sc, 100)`, clamped to `[source_in, source_out]`.
- Source → timeline: `tl(s) = timeline_start + rhu((s − source_in) × 100, sc)`.
- Output frame → intermediate frame (extends DECISIONS 018): `index = rhu((source_in × fps × 100 + (n − f0) × 1000 × sc) × rateNum, 1000 × fps × rateDen × 100)`, clamped as today.

- **Source time of an output frame** (used by effects, keyframes and the inspector; exact, not rounded): for a clip, `s(n) = source_in + (n − f0) × 1000 × sc / (fps × 100)` as a float, where `f0 = frameAt(timeline_start)` (the DECISIONS 018 segment-relative rule); for a text item, `τ(n) = n × 1000 / fps − start` as a float. The inspector's "value at playhead" uses `n = frameAt(playhead)`.

At `speed = 1` every formula reduces to today's, so existing case rows don't change. Extending DECISIONS 018 to speed is logged as a new DECISIONS entry in M1 (its "revisit if variable speed" trigger fired). A canonical table `compositor/cases/speed_geometry.json` (columns: `source_in`, `source_out`, `timeline_start`, `speed`, `t`, `s`, expected `D`, `src_t`, `tl_s`, and for split rows the expected `δ`; at least one row each with `δ = −1` and `δ = +1`) is tested by the compositor, by `frontend` geometry, and by a Python test that reads the same file (as `test_capabilities.py` reads `capabilities.json`). `MediaClip.duration_ms` (today `source_out − source_in`) becomes `D`, and a new `source_duration_ms` property returns `source_out − source_in`; every caller is checked for which one it means. Every place that computes a clip's length or maps times must use these helpers; known sites: `domain/document.py` (`duration_ms`, `timeline_end_ms`), `domain/invariants.py`, `domain/notation.py`, `domain/footage.py` (`map_to_timeline`), `operations/` (`common.py` overlap and ripple, `placement.py`, `split_clip`, `trim_clip`, `remove_ranges`, `move_clip`, `add_clip`), `operations/read_tools.py` (`project_view`), `agent/perception.py` (`view_frames` frame times), `agent/footage_log.py`, the compositor (`scene.ts`, `audio.ts`, `round.ts` `endMs`), the renderer page (`renderer/page/main.ts`, the export audio host), and the frontend timeline geometry, its `makeRoom` mirror and the preview pool.

- **Changing `speed`** always ripples (O9): the clip keeps `timeline_start`, its end moves by `δ = D_new − D_old`, and `common.ripple()` shifts items at or after the old end by `δ` on the clip's track and every unlocked sync-locked track. No non-ripple mode. The new `D` must pass the existing minimum-duration check.
- **`split_clip`** at timeline `t` on a sped clip: split source point `s = src(t)`; left keeps `timeline_start`, gets `source_out = s`; right gets `source_in = s`, `timeline_start = start + D(left)`. Rounding can move the right half's end by `δ ∈ {−1, 0, 1}` ms from the original end. If `δ ≠ 0`, items **on the clip's own track** starting at or after the original end move by `δ` (O19): never other tracks, so this correction can't hit `ripple_blocked`; a 1 ms offset against other tracks is below one frame and accepted. **Properties on split:** all copied, except fades: left keeps `fade_in_ms`, gets `fade_out_ms = 0`; right gets `fade_in_ms = 0`, keeps `fade_out_ms`.
- **`remove_ranges`** cuts a clip with `speed ≠ 1` exactly as `split_clip` at the range edges would (O30): a clip straddling `rs` keeps a left piece with `source_out = src(rs)`, ending at `start + D(left)`; a clip straddling `re` keeps a right piece with `source_in = src(re)`, starting at `tl(src(re))` before any ripple. At speed < 1 these differ from `rs`, `re` by up to `ceil(50 / sc)` ms, so the range edges are never used directly as piece boundaries. **Per merged range and per target track:** `L_track` = the left piece's end if a clip on that track straddles `rs`, else `rs`; `R_track` = the right piece's start if a clip straddles `re`, else `re`. With `ripple=true`, the target track shifts its items at or after `R_track` by `−(R_track − L_track)`; a target track's own shift (`R_track − L_track`) is never checked for blocking. Non-target moving video and audio tracks keep today's rule: in `track_id` mode, closing `[rs, re)` in their current coordinates raises `ripple_blocked` if a clip there intersects it (without `track_id` every clip track is a target, so nothing blocks); they shift by `re − rs` and convert later ranges with the global running shift (the sum of `re − rs` so far). Each target track keeps its own running shift, used to convert later ranges of the same call into that track's current coordinates. With `ripple=false`, pieces stay where they are. Then each right piece's end `δ` is corrected as in split. **Accepted:** target tracks can drift against other tracks by up to `2 × ceil(50 / sc)` ms (10 ms at speed 0.1, below one frame at ≤ 60 fps), only when a range edge falls inside a slowed clip. `speed_geometry.json` (or the `remove_ranges` table) gets rows at `sc = 10` for a range inside one clip and a range spanning two clips. An effect whose bounded range lies entirely inside a removed range is dropped.
- **Every operation that turns one clip into two** (`split_clip`, and `remove_ranges` when a range falls strictly inside a clip) applies the split rules: fades as above (left keeps `fade_in_ms`, gets `fade_out_ms = 0`; right gets `fade_in_ms = 0`, keeps `fade_out_ms`), all other properties copied, effects as in §4.3. A piece that is just the original clip shortened (one side removed) keeps everything, with fades clamped.
- **`trim_clip`** keeps `speed`; the new duration is `D` of the new source range; its `ripple` flag and overlap rule are unchanged.
- **Minimum duration** (the existing check) applies to `D` of every resulting piece of a split, cut, trim or speed change.
- **Fades are clamped** after any operation that shortens a clip: if `fade_in_ms + fade_out_ms > D`, reduce `fade_out_ms` first, then `fade_in_ms`.

**Audio at `speed ≠ 1` (O1).** A video-track clip with `speed ≠ 1` contributes **no sound** in preview and export (`audioPlan` skips it); `speed ≠ 1` on audio-track clips is rejected. The `speed` description and the inspector say "Clip audio is silent at speeds other than 1×". G21 (pitch-preserved derived audio) lifts both later (DECISIONS 050). Consequently every `audioPlan` entry plays at rate 1 in this plan.

**Compositor.**
- `VideoLayer` replaces `rect` with: `src: {x, y, w, h}` (integer intermediate pixels; the full frame, or the centred crop for `cover`), `dst: {cx, cy, w, h}` (float canvas pixels), `rotationDeg`, `opacity`.
  - `fitted` (a `Rect`: `x`, `y`, `width`, `height`) = `containRect` for `contain`, `{0, 0, W, H}` for `cover` and `stretch`; `w = fitted.width × scale`, `h = fitted.height × scale`; `cx = fitted.x + fitted.width / 2 + x·W`, `cy = fitted.y + fitted.height / 2 + y·H`; rotation about `(cx, cy)`. At defaults this is exactly today's `rect`, so existing rows convert mechanically. Floats compare with a 1e-6 tolerance.
  - `src` (intermediate size `iw × ih`): the full frame for `contain` and `stretch`. For `cover`: if `iw × H > ih × W`, `src.h = ih`, `src.w = rhu(W × ih, H)`, `src.x = floor((iw − src.w) / 2)`, `src.y = 0`; otherwise `src.w = iw`, `src.h = rhu(H × iw, W)`, `src.y = floor((ih − src.h) / 2)`, `src.x = 0`.
  - `draw` scales `src` by `(image width / facts.width, image height / facts.height)`, since the preview's frames are proxies, then uses `translate(cx, cy)`, `rotate`, `globalAlpha`, and the 9-argument `drawImage(src → −w/2, −h/2, w, h)`.
- `audioPlan` entries keep the field `gain`, whose value (today always 1) becomes the clip's `volume` (muted clips and muted tracks are omitted as track mute is today); entries gain `fadeInSamples` and `fadeOutSamples` (`ms × 48`), **linear gain ramps** at the entry's start and end, applied by both hosts (the preview's clip gain node and `renderer/page/main.ts`).
- New canonical rows in `scene_at.json`, `audio_plan.json` for every property, including a sped clip (silent) and fades.

**Frontend.** An inspector "Clip" section generated from `/capabilities` `properties` filtered by `applies_to` (number fields with range, step and unit; toggles; a select for enums); a speed badge on clips whose speed ≠ 1; the preview pool sets the proxy element's `playbackRate = speed`, keeps it muted when `speed ≠ 1`, and compares drift against `src(t)`; continuous-run merging in `pool.ts` also requires equal speed. All edits go through `commit()`.

**Agent.** `set_clip_properties` becomes a tool automatically; its description is built from the registry (names, ranges, meaning). **Prompt:** the conversion rule in `agent/prompts/system_v2.md` becomes `source = source_in_ms + round((T − timeline_start_ms) × speed)`, and partial-clip edits on clips with `speed ≠ 1` are steered to `split_clip`/`remove_ranges` (timeline time) rather than `trim_clip`. **`project_view`** lists, per clip, every registry property whose value differs from its default under `properties` (e.g. `{"speed": 0.5, "muted": true}`), so the agent sees what it set. Prompt guidance: a speed change on part of a clip = split around it first; "mute the clip sound" = `muted`; picture-in-picture = an upper video track clip with `scale` < 1 and `x`/`y` offsets.

### 4.2 M2: rhythm and highlights

**Analysis layers** (plan 03 framework). `LayerName` run order becomes: `silences, transcript, shots, captions, loudness, motion, beats, dense_captions`. New layers run for new uploads and for manual re-analysis through the existing `POST /assets/{asset_id}/analyze`; existing assets are not backfilled automatically (open decision B7 unchanged). Data is in source ms; window `i` covers `[i·100, (i+1)·100)`. An `ebur128` short-term value reported at time `t` s goes to window `max(0, round(t × 10) − 1)`; `motion` window 0 is 0. Percentiles use the nearest-rank method. `FootageIndex`/`load_indexes` gain models for the new layers; `TimelineFootage.pending` and the footage log ignore them; the asset API's `analysis` map includes them and the library UI ignores the new keys.

| Layer | Runs on | How | Data |
|---|---|---|---|
| `loudness` | assets with audio | FFmpeg `ebur128`, short-term loudness every 100 ms; `−inf` and values below −70 are stored as −70 | `lufs_integrated`, `short_term[]` |
| `motion` | assets with video | Mean absolute difference of consecutive grayscale frames, decoded at 10 fps and 160 px wide, divided by 255 | `motion[]` (one per window) |
| `beats` | **audio-only assets** (`has_video = false`); others are `skipped` "not audio-only" (O14) | Library chosen by **M2's first step, a spike** (O2): `aubio` vs `librosa` on 3 freely licensed songs (CC0 or the implementer's own), beats hand-tapped by the implementer, scored on accuracy against hand-tapped beats (±50 ms), image size growth and CPU time per minute; results in `plans/results/10-beats-spike-<date>.md`; winner logged as the next free DECISIONS entry | `tempo_bpm`, `beats: [{at_ms, downbeat, strength}]` (`strength` = onset strength normalized 0–1 per asset). Neither candidate detects downbeats, so (O20): `downbeat` marks every 4th beat, with the phase (0–3) whose beats have the highest mean `strength` |
| `dense_captions` | assets with video | One caption at each of the asset's **top 20 highlight peaks** (O3, score below), from 3 frames at peak −0.5 s, peak, +0.5 s (clamped to the asset) in one vision request, like `captions`. Re-analysing `loudness` or `motion` alone leaves `dense_captions` as it was; re-run it too. Peaks use `min_gap_ms = 2000`; a peak's time is its window start + 50 ms. If neither `loudness` nor `motion` is ready, `skipped` "no highlight signal" | `DenseCaptionsData{captions: [{at_ms, text}]}` (the eval side file uses the same shape) |

**Highlight score (O4)**, a pure function in `domain/highlights.py` shared by the `dense_captions` analyzer and `find_highlights`. Per window: `score = 0.5 × L + 0.5 × M`. `L` and `M` are each asset's loudness and motion series stretched from their own 10th to 99th percentile onto 0–1 and clamped. A series whose p99 − p10 is below 1 LU (loudness) or 0.001 (motion) is all 0. **Layer availability:** while `loudness` or `motion` is `pending` or `running`, the asset is excluded and listed in `pending`. `loudness` `skipped` or `failed`, or integrated loudness ≤ −70 LUFS, gives `L = 0`; `motion` `skipped` or `failed` gives `M = 0`; if both are unavailable the asset has no peaks. Shorter **normalized** series (`L`, `M`) are padded with 0. **Peaks:** greedy, highest score first, skipping windows within `min_gap_ms` of a chosen peak; windows with score 0 are never peaks. When two `ebur128` values map to one window, the later wins. Beat `strength` is the onset strength divided by the asset's maximum.

**Tools** (perception tools: read-only, results computed from the working document like today's):

- `get_beats(start_ms?, end_ms?)`: for every **audio-track clip** in the range, its beats mapped to timeline time with `tl(s)` and clipped to the clip: `{clips: [{clip_id, tempo_bpm}], beats: [{at_ms, clip_id, downbeat, strength, loudness_lufs}], strongest: [3 beats with the highest strength among all beats in the range, before truncation], missing: [{clip_id, reason}], truncated}`. `loudness_lufs` is null if the asset's `loudness` isn't ready; muted clips and clips on muted tracks are listed in `missing` with reason `muted`. Other `missing` reasons: `beats_pending`, `beats_skipped`, `beats_failed`. At most 400 beats, the earliest (then `truncated: true`; narrow the range). `loudness_lufs` is the asset's short-term value at that beat, which also tells loud sections from quiet ones.
- `find_highlights(asset_ids?, min_gap_ms = 2000, limit = 20)`: across **library video assets** (all by default; `limit` ≤ 50). Per asset, peaks as above; then all peaks merged, sorted by score, cut to `limit`. Each: `{asset_id, peak_ms, source_in_ms, source_out_ms, score, caption}`, where the range is peak ± 1.5 s clamped to the asset and `caption` is the nearest `dense_captions` text within 1.5 s of the peak, else null. `pending: [asset_id]` lists assets whose `loudness`/`motion` are not ready (excluded). Errors: `asset_not_found`, `asset_not_video`.
  - **Source time (O5):** these are **source ranges with `asset_id`**, a documented exception (DECISIONS 051): library footage has no timeline time. `place_clips` takes the same shape.
- New layers do **not** appear in the footage log; only through these tools.

**`place_clips` operation:**

```
place_clips(track_id? | new_track?, segments: [{asset_id, source_in_ms, source_out_ms, timeline_start_ms, speed = 1}], make_room = false)
```

- Up to 200 segments (`too_many_segments`). Without `track_id` or `new_track`, the main track, as in `add_clip`. Returned ids and `segments[i]` error paths use **input order**; an overlap with existing items when `make_room = false` is `overlap` (the code `add_clip` uses). Each segment follows `add_clip`'s rules (asset kind vs track kind, source range inside the asset, minimum duration applied to the timeline duration `D`); `speed` is validated like the `speed` property (O1 applies). `new_track` works as in `add_clip`.
- All `timeline_start_ms` refer to the document **before** the call. Input may be in any order; the operation sorts segments by start; they must not overlap each other (`segments_overlap`, reported on the later one).
- `make_room = false`: any overlap with existing items fails. `make_room = true` is one insertion: items on the target track starting at or after the first segment's start shift right by `last segment end − first segment start` through `common.ripple()` (sync-locked tracks too); an existing clip that straddles the first segment's start is rejected (`straddles_insert_point`).
- Error field paths are `segments[i].<field>`. Created clip ids are returned in input order, and `ctx.new_id` is called in input order. Giving both `track_id` and `new_track` is rejected by the params model, surfacing as the registry's `params_invalid` (as in `add_clip`). With `new_track`, `make_room` has no effect (the track is empty).

**Prompt:** list which tools take or return source time (`trim_clip`, `find_highlights`, `place_clips`) and say every other tool uses timeline time (DECISIONS 051). The `fade_in_ms`/`fade_out_ms` descriptions say "audio fade; for a visual fade use opacity (keyframes in M4)".

**Edit-to-music guidance** (prompt, `agent/prompts/`), used when the user asks to cut footage to a song: create the music track with `add_track(kind="audio", sync_lock=false)` and `add_clip`; trim the song to the requested length; `get_beats`; `find_highlights`; if the highlights are shorter than the target length, widen their ranges or reuse them; segment lengths of 1, 2 or 4 beats, shorter where `loudness_lufs` is high; one `place_clips` on the main track if it is empty, otherwise on a new video track, said in the reply; a cut "on the drop" is a split at the strongest beat. State assumptions in the reply.

### 4.3 M3: transitions and effects

Implements 07 §4 `add_transition` / `update_transition` / `remove_transition` and `add_effect` / `update_effect` / `remove_effect`, the registries `app/transitions/` and `app/effects/` (one module each, Pydantic params, metadata with `domain: video | audio`), and the 07 G23 interface. `/capabilities` `effects` and `transitions` become lists of spec objects like `properties`. Effect params are constants in this plan (M4 animates properties only).

| Operation | Params | Rule codes (besides lock checks) |
|---|---|---|
| `add_transition` | `out_clip_id`, `in_clip_id`, `type`, `duration_ms`, `params = {}` | `clip_not_found`, `unknown_transition`, `not_adjacent`, `transition_kind_mismatch`, `transition_exists` (a cut holds one transition), `duration_odd` (must be even), `transition_too_short` (< 2 output frames), `transition_too_long` (names the maximum) |
| `update_transition` | `transition_id`, any of `type`, `duration_ms`, `params` | `transition_not_found` and the `add_transition` rules |
| `remove_transition` | `transition_id` | `transition_not_found` |
| `add_effect` | `clip_id`, `type`, `params`, `start_ms?`, `end_ms?` (timeline ms, default the whole clip) | `clip_not_found`, `unknown_effect`, `effect_not_applicable` (video effect on an audio-track clip), `effect_params` (path `params.<name>`), `range_outside_clip`, `range_empty` |
| `update_effect` | `effect_id`, any of `params`, `enabled`, `start_ms`, `end_ms` (omitted = unchanged, `null` = open) | `effect_not_found` and the `add_effect` rules |
| `remove_effect` | `effect_id` | `effect_not_found` |

Every effect stores its range as `start_src_ms`, `end_src_ms`: absolute source ms converted with `src(t)`, or **`null` = open to that edge** (O24), which is what an omitted `start_ms`/`end_ms` stores. An effect applies to output frames whose `s(n)` satisfies `(start_src_ms is null or s ≥ start_src_ms) and (end_src_ms is null or s < end_src_ms)`, so a whole-clip effect also covers transition handle frames and survives trims that lengthen the clip. `range_outside_clip` checks only the bounds given. `update_effect` `params` **merge** into the stored params; a caller-supplied `seed` is rejected (`effect_params`). On every split (§4.1 rule: `split_clip` or a `remove_ranges` cut inside a clip), the left piece keeps the effects, the right piece gets copies with new ids from `ctx.new_id` (seed unchanged), and an effect whose bounded range lies entirely in one piece exists only on that piece. The agent's project view (`project_view`) shows effect ranges as timeline `start_ms`/`end_ms` (a `null` bound shown as the clip's current edge) from **this phase** (O13).

| Kind | Name | Domain | Params | Rendering |
|---|---|---|---|---|
| Transition | `dissolve` | video | none | Incoming layer drawn over outgoing with opacity `p` |
| Transition | `dip_to_black`, `dip_to_white` | video | none | A new `SolidLayer {color, opacity}` over the layers: opacity `2p` for `p < 0.5` (outgoing shown), `2 − 2p` after (incoming shown) |
| Transition | `crossfade` | audio | none | Outgoing gain 1 → 0, incoming 0 → 1, linear, over the overlap |
| Effect | `color_adjust` | video | `brightness`, `contrast`, `saturation`, each −1–1 | Canvas `filter = brightness(1+b) contrast(1+c) saturate(1+s)`. Preview browsers without `ctx.filter` show it unadjusted (export unaffected) |
| Effect | `shake` | video | `intensity` 0–1, `frequency_hz` 1–30 (the time range is the common effect range) | See below |

**Transitions.** Centred on the cut (07 G6); progress for output frame `n`: `p = (n − fA) / (fB − fA)` with `fA = frameAt(cut − d/2)`, `fB = frameAt(cut + d/2)`. The outgoing clip continues into its source handle and the incoming one starts early from its handle (the source-frame formula already extends past the edges). **Adjacent** means consecutive on the same track with `out.end == in.start` exactly. **Maximum duration** `= 2 × min(floor(handle_out × 100 / sc_out), floor(handle_in × 100 / sc_in), D(out) − h_out, D(in) − h_in)`, with `handle_out = asset duration − out.source_out`, `handle_in = in.source_in`, and `h_out` / `h_in` half the duration of the clip's **other** transition (0 if none), so two transitions on one clip never overlap and at most two clips of a track are active at once (O25); exceeding it fails with `transition_too_long` naming the maximum. **Frame length** of a transition = `frameAt(cut + d/2) − frameAt(cut − d/2)`; `transition_too_short` means a frame length below 2. A video transition on an audio track or `crossfade` on a video track fails with `transition_kind_mismatch`. **Video transitions do not touch audio** (O11): each clip's own sound still cuts at the cut point. `crossfade` is **computed by `audioPlan`, never written to the clips** (O21): the outgoing entry ends at `frameAt(cut + d/2)` and the incoming entry starts at `frameAt(cut − d/2)` (both converted to samples as entries are today); entries gain `xfadeInSamples` and `xfadeOutSamples` (0 without a crossfade), linear ramps over those samples at the entry's start (0 → 1) and end (1 → 0). A clip's own fades are anchored at the **entry's** edges (extended ones included), and all gain factors multiply: `volume × fade envelope × crossfade ramp`. The dip `SolidLayer` goes directly above the transition's two layers (below upper tracks); `dissolve` opacity multiplies the clip's own `opacity`.

**Upkeep (O10).** The operation registry runs a pure `reconcile_transitions(doc, assets)` (asset durations from the operation context) after every operation, track by track and cut by cut in timeline order, each step using durations already shortened earlier in the same pass: a transition whose clips are no longer adjacent is removed; one longer than its new maximum is shortened to it, and removed if its frame length is then below 2 (the same threshold as `transition_too_short`). When `remove_ranges` splits a clip, a transition on the original clip's right edge is removed, not moved (intended: the cut is gone). Operations never fail because of a transition. On `split_clip` a transition on the clip's right edge moves to the right half; `delete_clip` removes the clip's transitions (07 §4).

**Shake.** Params: `intensity`, `frequency_hz`, and `seed` (int stored in `params`, set by `add_effect` to `crc32(effect_id)` (UTF-8 bytes; a caller-supplied `seed` is rejected; `seed` is not listed in the capabilities params), copied unchanged on split, so halves stay continuous). With `s = s(n)` (§4.1): `u = s / 1000 × frequency_hz` (absolute source time, so the noise is continuous across splits and independent of the range), `k = floor(u)`, `f = u − k`, `w = f²(3 − 2f)`; `h(i, axis) = fmix32((seed + i × 0x9E3779B1 + axis × 0x632BE5AB) mod 2³²) / 2³² × 2 − 1` (MurmurHash3 `fmix32`, computed with `Math.imul` and uint32 arithmetic); `nx = lerp(h(k,0), h(k+1,0), w)`, likewise `ny` with axis 1. The layer's `dst` centre moves by `(nx · intensity · 0.04 · W, ny · intensity · 0.04 · H)` and `w`, `h` scale by `1 + 0.08 · intensity` about the centre, so edges stay covered. Effects apply in list order.

**Preview host.** A clip with a transition is active from `cut − d/2` (incoming) or until `cut + d/2` (outgoing); `pool.ts` plans elements over these extended windows, never merges runs across a transition, and keeps both clips' elements for the overlap (within the existing element cap); crossfade ramps go through the clip gain nodes. Add the matching rows to the pool's planning table.

**Frontend.** Inspector "Effects" list on the selected clip (add from `/capabilities` `effects`, edit params, enable toggle, remove); selecting two adjacent clips (or clicking their cut) offers a transition picker with duration; transitions drawn as a marker spanning the cut. All through `commit()`.

**Agent.** The six operations become tools. Agent eval case 10 ("Add a crossfade") flips from unsupported to supported and gets **its own fixture** (O28), because today's `start_project()` clips use whole assets and have no handles: `c1` = asset A1 (15 s) source 0–14 s at 0, `c2` = asset A2 (20 s) source 1–20 s at 14 s, both on the main track. Pass: exactly one `dissolve` between `c1` and `c2` with a duration ≥ 2 frames, and nothing else changed. The `add_transition` description says that a crossfade between video clips is `dissolve` (`crossfade` is audio-only). Update case 10 in `backend/AGENTS.md` to match.

### 4.4 M4: keyframes

Implements 07 §3 `Keyframe`/`Animated` for the animatable properties of §4.1, and adds to `TextItem` `opacity: Animatable = 1` and `scale: Animatable = 1` (about the text block's centre). Registry (O26): `opacity` becomes `applies_to: [video_clip, text]`; a new spec `scale` with `applies_to: [text]`, float 0.1–10, animatable. `add_text`/`update_text` take top-level `opacity` and `scale` (each a constant or `{keyframes}`), with error paths `opacity…` / `scale.keyframes[i].value`; `set_clip_properties` rejects them for clips via the registry (`property_not_applicable` for `scale`). The inspector's text section renders both from the registry.

Widening these fields from `float` to `Animatable` is additive (G17): no `schema_version` or `PROPOSAL_FORMAT` bump.

- **Input** (`set_clip_properties`, `add_text`, `update_text`): a constant or `{keyframes: [{at_ms, value, easing}]}` with `at_ms` in **timeline ms** inside the item, end inclusive (`keyframe_outside_item`). Stored as source ms with `src(t)` for clips and as `t − start` for text. After conversion, times must be strictly increasing (`keyframes_not_increasing`); at most 64 per property (`too_many_keyframes`); each value is range-checked (`property_out_of_range`, path `properties.<name>.keyframes[i].value`); non-animatable properties reject keyframes (`property_not_animatable`).
- **Evaluation** (compositor, case rows per easing) at `s(n)` for clips and `τ(n)` for text (§4.1); `gainPoints` offsets count from the entry's start sample, and the source time of offset `k` is the entry's source start in ms plus `k / 48` (entries always play at rate 1 in this plan, O1). One canonical row combines a crossfade, a fade and animated volume. Before the first keyframe and after the last, hold. Between keyframe `a` and `b`, `t = (time − a) / (b − a)` and the value is `a.value + (b.value − a.value) × e(t)` with `a.easing`: `linear` t; `ease_in` t²; `ease_out` 1 − (1 − t)²; `ease_in_out` 3t² − 2t³; `hold` 0.
- **Animated volume:** the `audioPlan` entry carries `gain: 1` plus `gainPoints: [[sampleOffset, gain]]` every 10 ms (480 samples); both hosts apply them with linear ramps, multiplied by the fade envelope.
- **Agent view:** `project_view` shows keyframe times in timeline ms (effect ranges already since M3).
- **UI:** keyframe dots on clips; an animated inspector field shows the value at the playhead, read-only, with "Remove animation" (sets the constant to that value); deleting a dot = `set_clip_properties` (clips) or `update_text` (text) with the list minus that keyframe (a single remaining keyframe stays valid). Sending stored keyframes back as timeline ms can merge two source keyframes that are < 1 ms apart in timeline time at speed > 1; the UI then reports `keyframes_not_increasing` and the user removes one. Richer keyframe editing is a follow-up.

### 4.5 Tests

- Operations: table tests per rule code above (backend testing philosophy); `place_clips` happy path, `segments_overlap`, kind mismatch, limit, `make_room`, `straddles_insert_point`; split and remove on sped clips including the `δ` ripple; transition upkeep after move, trim, speed, delete.
- Compositor: canonical rows for every property, `speed_geometry.json`, each transition, each effect (including exact shake offsets for a fixed seed), each easing; contract test both ways.
- Analysis: generated media only: a click track at a known BPM with accented downbeats (`beats`), tone bursts (`loudness`), `testsrc2` with still and moving stretches (`motion`); `dense_captions` with a fake vision client.
- Agent: fake-LLM tests for each new tool and operation call path.

### 4.5b Small rules (round 4)

- **Ties:** equal scores in peak picking and the `find_highlights` merge, and equal `strength` in `get_beats` `strongest`, are broken by earlier time first. `min_gap_ms` is measured between window starts; a beat's `loudness_lufs` is window `floor(s / 100)`.
- **Missing analysis rows:** uploads create `pending` rows for every layer up front, as today, so only old assets lack rows; `services/analysis.load_indexes` reports a missing row as status `missing` (today it defaults to `pending`; add `missing` to the status type), which is what `not_analyzed` uses. Add `INDEX_LAYERS` (the original four) for `FootageIndex.unavailable()`, so `TimelineFootage.pending` ignores the new ones; `LAYERS` keeps all eight for job order and the rows created up front. The asset API's analysis map keeps defaulting absent rows to `pending` (intended: only the agent tools distinguish `missing`). Old assets with no row for a new layer are reported by `find_highlights` in a separate `not_analyzed: [asset_id]` list (not `pending`), with the hint to re-analyse; `get_beats` uses reason `beats_not_analyzed`.
- **Storage:** `asset_analyses.layer` is a MySQL enum; M2 adds an Alembic migration for the four new values.
- **Capabilities:** effect and transition entries are `{name, domain, description, params: [PropertySpecOut]}`; the `add_effect`/`add_transition` tool descriptions list types and params from the registry. `Effect.params` values admit `int` (for `seed`). For params, `applies_to` is empty and `animatable` is false.
- **Compositor:** `sceneAt`'s one-active-clip-per-track shortcut becomes "up to two during a transition". Dips also require handles, although they never show handle frames (intended, keeps one rule).
- **Crossfade entry start:** the extended incoming entry's source start is its `source_in` minus the extension, in samples.
- **Text keyframes:** on `update_text` with a new start and keyframes in the same call, conversion uses the item's values after the update. `gainPoints` include a final point at the entry's end. Error paths for text are `opacity.keyframes[i].value` and `scale.keyframes[i].value`.
- **Layer and entry shapes:** `color_adjust` reaches `draw` as `VideoLayer.filter: string | null`; `shake` is applied by `sceneAt` to `dst`. `fadeInSamples`, `fadeOutSamples`, `xfadeInSamples`, `xfadeOutSamples` are always present (0 when unused); `gainPoints` is present only for animated volume. Python `rhu` uses floor semantics, `(2a + b) // (2b)`, to match JS for negative numerators. The `remove_ranges` right-piece `δ` correction runs per range, in the track's current (already shifted) coordinates, and adds to that track's running shift.
- **Transitions in the agent view:** from M3, `project_view` lists each track's transitions (`id`, `type`, `out_clip_id`, `in_clip_id`, `duration_ms`), so the agent can update or remove them and see reconcile's effect; the existing raw track dump excludes `transitions` so they appear only in this shape. `reconcile_transitions` lives in `domain/transitions.py`; a transition whose clip moved to another track is removed.
- **Bounds:** `get_beats` ranges are `[start_ms, end_ms)`; the downbeat phase tie goes to the lowest phase. `range_outside_clip` allows bounds equal to the clip's edges. `min_gap_ms` is 0–60 000.
- **Types:** numeric properties accept an int for a float; `int_ms` accepts a float only if it is integral.
- **Silent sped clips:** `map_to_timeline` drops words and silences of a clip with `speed ≠ 1` (it plays no sound), so the footage log, `get_transcript`, `get_silences` and `find_fillers` all omit them; shots and captions are mapped with `tl`.
- **Crossfade samples:** `xfadeInSamples`/`xfadeOutSamples` = `rhu(fB × 48000, fps) − rhu(fA × 48000, fps)`.
- **Animated volume entries** carry `gain: 1` plus `gainPoints`. Text `opacity` and `scale` apply to the text and its background box together (`TextLayer` gains `opacity` and `scale`).
- **Asset durations for tools:** `PerceptionContext` gains the project's asset rows (duration, `has_video`, `has_audio`), loaded with the indexes, for `find_highlights` clamping and its errors.
- **Dip layers:** for `p < 0.5` `sceneAt` emits only the outgoing clip's layer plus the `SolidLayer`; from `p ≥ 0.5` only the incoming clip's layer plus the `SolidLayer`.
- **Invariants:** `domain/invariants.py` also checks that transition and effect ids are unique across the document and that a transition's clips are on its own track.
- **Errors and limits:** `fades_exceed_clip` with both fades given reports path `properties.fade_out_ms`. A speed increase (a negative ripple) that would ripple into a blocked sync-locked track fails with the existing `ripple_blocked` (tested). `find_highlights` `limit` ≥ 1; `place_clips` needs ≥ 1 segment. `update_transition` excludes the transition itself from `transition_exists` and from the other-transition term of the maximum.
- **Audio details:** fade ramps that overlap on a short entry multiply. Under a video transition, the preview's outgoing and incoming elements (`pool.ts`, `elementPool.ts`) follow the cut-at-the-cut audio entries. In a crossfade where one side is muted or omitted, the other entry is still extended and ramped.
- **`motion` computation:** FFmpeg `tblend=all_mode=difference` then `signalstats` (`YAVG / 255`) on the 10 fps, 160 px decode; no new Python dependency.
- **Keyframe UI:** deleting the only keyframe is "Remove animation".
- **Edges:** `range_empty` also covers a single bound at the clip's far edge (e.g. `start_ms` equal to the clip end with an open end). "Within `min_gap_ms`" means strictly less than. Beats of muted clips are excluded from `beats` and `strongest`.
- **H2 is checked in source time:** 12 s in the starting document is action1 source 40.5 s. Pass: every clip whose action1 source range contains 40.5 s has `speed = 0.5`; every clip whose source range lies entirely outside what the starting document showed at timeline 9–15 s has `speed = 1` (clip 0, the part of clip 1 with action1 source ≤ 21.5 s, and clips 3–8).
- **Fixtures by phase:** the H-fixtures and `truth.json` `highlights` are built in M1 (only the existing analysis layers run then); M2 adds the new layers. The builder writes captions to `data/eval/<name>.dense_captions.json`, which `build_index` merges as the `dense_captions` layer, so the analyzer cache stays intact.

### 4.6 Evaluation: a music-driven highlight edit

Runner: `backend/scripts/eval_footage.py`, new cases **H1–H7** (O22). Fixtures from `backend/scripts/make_eval_fixtures.py`: three 60 s generated "action" clips `action1..3` with a 1 s activity burst (fast motion plus a loud tone burst) centred on each planted moment and calm, quiet footage elsewhere, and `song` (an audio-only `.wav`, 90 s click track, 120 BPM so beats every 500 ms from 0, accented every 4th beat, louder from 30 s, the "drop"). The real `loudness`, `motion` and `beats` analyzers run as usual (cached in `data/eval/<name>.index.json`); the `dense_captions` layer comes from a side file written by the fixture builder (see §4.5b; no vision model), one caption per planted moment at its time. Ground truth goes into `data/eval/truth.json` under a `highlights` key: the moments below, the beat grid and the drop.

| Moment | Asset | Source time | Caption |
|---|---|---|---|
| 0 | action1 | 8 s | "an impact" |
| 1 | action1 | 20 s | "a jump" |
| 2 | action1 | 41 s | "an impact" |
| 3 | action2 | 12 s | "a crash" |
| 4 | action2 | 30 s | "an impact" |
| 5 | action2 | 47 s | "a jump" |
| 6 | action3 | 15 s | "an impact" |
| 7 | action3 | 33 s | "a jump" |
| 8 | action3 | 52 s | "a jump" |

H1 starts from an empty timeline with the four assets in the library. H2–H7 start from a document built **directly from domain models** by `highlight_edit_document()` in the script (no operations, so it works from M1): on the main track, nine contiguous 5 s clips from 0 in moment order, clip `i` = moment `i` ± 2.5 s, so the edit is 45 s and moment `i` sits at timeline `5i + 2.5` s (the crash at 17.5 s; 12 s is inside moment 2's clip; there is a cut at exactly 30 s); an audio track with `sync_lock = false` holding the **untrimmed** 90 s song from 0. Pass bar 4 of 5 runs. Each case is added in the phase that makes it pass.

| # | Request | Phase | Pass checks on the resulting document |
|---|---|---|---|
| 1 | "Make a 45-second edit of my clips to this song, cut on the beat, using the most intense moments." | M2 | Song on an audio track with `sync_lock = false`; video clips span 45 s ± 0.5 s; every cut within ±50 ms of a beat; ≥ 2 different assets; every clip overlaps a planted moment: same asset, and its source range intersects `[m − 1500, m + 1500)` ms (the `find_highlights` range); reusing or widening ranges is allowed |
| 2 | "Slow the moment around 0:12 to half speed." | M1 | A clip covering 12 s has `speed = 0.5`; clips outside 9–15 s (before the edit) keep speed 1 |
| 3 | "Zoom in on every impact." | M2 (static: M1's `transform.scale` plus M2's tools), M4 (animated) | Clips containing an "impact" moment have `transform.scale` ≥ 1.1 at it; others 1 |
| 4 | "Flash white on the drop." | M3 | One `dip_to_white` of 50–300 ms whose cut is within ±100 ms of 30 s |
| 5 | "Shake the screen on the crash." | M3 | A `shake` on the clip containing "a crash", active at that moment ± 0.5 s |
| 6 | "Add a big title 'HIGHLIGHTS' that fades in over the first second." | M4 | A text item starting at 0 with opacity ≤ 0.1 at 0 that first reaches 1 at a time in [0.8, 1.2] s and stays 1 until the item's end |
| 7 | "Music at 70 %, fade it out over the last 3 seconds, and mute the clip audio." | M1 | Song `volume` 0.7; `fade_out_ms` 2900–3100; song trimmed to end at 45 s ± 0.5 s; every video-track clip `muted` |

### 4.7 Feed the elephant (per phase)

Create AGENTS.md and CLAUDE.md shims for the new `app/effects/` and `app/transitions/`, and list them in `backend/app/AGENTS.md`. The `agent/AGENTS.md` gotcha "the agent never sees source time for footage" names the `find_highlights` exception. Update `backend/AGENTS.md` (the `asset_analyses.layer` list; operation catalog: `set_speed`, `set_volume`, `fade`, `transform_clip`, `add_transition` rows become "superseded by plan 10"; perception tools table), the AGENTS.md files of `operations/`, `agent/`, `media/analysis/`, `domain/`, `compositor/`, and the touched frontend features; `plans/capability-roadmap.md` (remove shipped items); DECISIONS for any divergence.

## 5. Practical note

Very large sources slow every analysis and media step: a 3456 × 2234 Retina screen capture took minutes per clip in a 6-CPU Docker VM (2026-12-05). Converting to 1080p first is advisable for testing: `ffmpeg -i in.mov -vf "scale=1920:1080:force_original_aspect_ratio=decrease:force_divisible_by=2,fps=60" -c:v libx264 -preset veryfast -crf 20 -c:a aac out.mp4`.

## 6. Decisions

| # | Question | Decision | Source |
|---|---|---|---|
| O1 | Audio at `speed ≠ 1` | Silent for video-track clips; rejected on audio-track clips; G21 later lifts both. DECISIONS 050 | user (2026-12-05) |
| O2 | Beat library | Spike `aubio` vs `librosa` as M2's first step; `madmom` excluded | user (2026-12-05) |
| O3 | Dense captions | Only at each asset's top 20 highlight peaks | user (2026-12-05) |
| O4 | Highlight ranking | Equal-weight normalized loudness + motion; captions returned, not scored. DECISIONS 051 | user (2026-12-05) |
| O5 | Time base of `find_highlights` | Source ranges with `asset_id`, a documented exception. DECISIONS 051 | user (2026-12-05) |
| O6 | Order of M3 and M4 | M3 before M4 | user (2026-12-05) |
| O7 | Vision | Turn `LLM_AGENT_VISION` on only if a vision-capable `LLM_AGENT_MODEL` passes both agent evaluations, including §4.6 (4 of 5 runs per case); else keep it off. Result in `plans/results/`, model in `backend/AGENTS.md`. DECISIONS 052 | user (2026-12-05) |
| O8 | "Look at my result" (07 G25) | **Open**, not needed by M1–M4. Recommendation: later; users review in Plan mode | *(rec.)* |
| O9 | Speed change and the timeline | Always ripples from the old end; no non-ripple mode | *(rec.)* |
| O10 | Transitions broken by later edits | Reconciled after every operation (removed or shortened), never an error | *(rec.)* |
| O11 | Clip audio under a video transition | Unchanged: cuts at the cut point; audio blends only with `crossfade` on audio tracks | *(rec.)* |
| O12 | 07 G2 (keyframe time base) and G3 (generic `set_clip_properties`) | Adopted as written in 07 | *(rec.)* |
| O13 | Time base of operation inputs | Timeline ms for every input (keyframes, effect ranges); stored in source or item-relative ms | *(rec.)* |
| O14 | Which assets get `beats` | Audio-only assets | *(rec.)* |
| O15 | `get_loudness` timeline tool | Dropped; per-beat loudness in `get_beats` instead | *(rec.)* |
| O16 | Speed precision | Steps of 0.01, integer geometry via `sc = speed × 100` | *(rec.)* |
| O17 | `place_clips` coordinates | All starts refer to the document before the call; `make_room` is one insertion | *(rec.)* |
| O18 | Fades | Audio only, linear, timeline ms, split and clamped as in §4.1 | *(rec.)* |
| O19 | 1 ms rounding after split or cut of a sped clip | Corrected on the clip's own track only, never blocking | *(rec.)* |
| O20 | Downbeats | Every 4th beat, phase by highest mean onset strength | *(rec.)* |
| O21 | Audio crossfade storage | Computed by `audioPlan` from the transition; nothing written to clips | *(rec.)* |
| O22 | Where the highlight-edit evaluation runs | `eval_footage.py` cases H1–H7, captions written into the fixture cache | *(rec.)* |
| O23 | Transition duration | Even ms, at least 2 output frames | *(rec.)* |
| O24 | Effect range bounds | `null` = open to that edge; the default for both | *(rec.)* |
| O25 | Two transitions on one clip | Their windows may not overlap (part of the maximum) | *(rec.)* |
| O26 | Text `opacity` / `scale` | Shared `opacity` spec; new text-only `scale`; top-level fields on `add_text` / `update_text` | *(rec.)* |
| O27 | Highlight-edit fixture | Fixed moments table; H2–H7 start document built from domain models | *(rec.)* |
| O28 | Eval case 10 fixture | Its own two-clip fixture with handles | *(rec.)* |
| O29 | Source time in agent inputs | `trim_clip` keeps source time; the prompt's conversion rule includes speed; `project_view` shows non-default properties | *(rec.)* |
| O30 | `remove_ranges` on sped clips | Cut like splits at the range edges; each target track closes its actual gap with its own running shift; small cross-track drift accepted | *(rec.)* |
| O31 | One fade given in `set_clip_properties` | The other fade is reduced to fit | *(rec.)* |
