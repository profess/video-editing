# Goldfish review of plan 10, round 2 for the Mac app

**Reviewed:** [10-editing-toolkit.md](../10-editing-toolkit.md), all four stages, as git blob `cb619ba` (never committed; it is the file with the findings of [round 1](10-editing-toolkit-goldfish-round-1.md) worked in), on 2026-12-27, by a fresh read-only agent. It read round 1 only after its own review. **Outcome:** M1, M3 and M4 `passed`, M2 `changes-needed`.

**Status of the findings:** all 8 were worked into the plan afterwards, as proposed. Finding 5 uses the second option (the outgoing clip fades too where the incoming one doesn't cover it). No round has reviewed those last changes.

---

## Report

**Result:** M1, M3 and M4 are ready. M2 needs one short addition, because its first step needs work only a person can do. I found 1 blocking and 7 minor findings. No repo file was changed. I settled my own findings before opening the round 1 report.

### 1. Comprehension

Today the app can cut, move and title clips. The plan adds four stages that the user and the agent reach through the same operations.

- **M1:** optional clip fields for speed, volume, mute, sound fades, opacity, scale, position, rotation and fit. `set_clip_properties` sets them on many clips. A clip with a speed stores its timeline length, and its positions are measured from its middle. It is silent. Speed ripples by default, and `ripple=false` leaves everything else in place.
- **M2:** index layers for loudness, motion, beats and moments, the tools `get_beats` and `find_highlights`, and `place_clips`, which never moves anything.
- **M3:** a transition stored on the incoming clip. It plays only while it fits and is never repaired. A file that runs out holds its first or last picture. Four colour looks and a deterministic shake are more clip fields.
- **M4:** keyframes for opacity, scale, x, y and volume, in source time for clips and from the start for texts. `replace` sets the whole animation, `add` joins single keyframes.

Preview and export share `src/playback/`, so they can't differ. The measure of success is an edit of action footage to a song (H1 to H7).

**Out of scope:** sound at other speeds, speed ramps, reverse, manual crop, dragging on the preview, stacked effects, blend modes, looking at the edited picture, automatic loudness.

### 2. Findings

#### Blocking

**1. M2, §4.2 "First step of M2": the test needs a person, and the plan doesn't say who. Certain.**
- It asks for "three real songs that may be used freely, beats tapped by hand for 60 s each", before anything is built on the beats.
- A coding session can't tap beats. The plan names no songs, no place for the files, no format for the taps and no person. `blocked_by` lists only §6.
- *Blocks:* the test in step (a), then `get_beats` and H1. The tracker code, step (b), `place_clips` and `find_highlights` can go on.
- *Fix:* "The user supplies three songs and taps along; until then, everything in M2 but `get_beats` and H1 can be built. Files: `data/eval/beats/<name>.m4a` and `<name>.txt`, one time in ms per line." Add it to `blocked_by`.

#### Minor

**2. M1, §4.1 `edit_issues.cpp`: using `timeline_at` for `cut_in_word` breaks an existing test. Certain.**
- `timeline_at` is limited to the clip. Today a cut word's times may reach past it (`edit_issues.cpp`, `find_cut_words`).
- `footage_test.cpp:331` has a clip of source 4000–5300 at 0 and expects `cut_in_word c 1060-1460`. With `timeline_at` the result is 1060–1300.
- The change isn't needed: clips with a speed are skipped there, so today's offset stays right.
- *Fix:* "`cut_in_word` keeps its offset; it skips `is_silent` clips."

**3. M1, §4.1 drags: an edge put back where it was still trims the clip. Certain (calculated).**
- "If the source time doesn't change, nothing does" doesn't cover this, because `span` of the unchanged length can give another source time.
- At 300 %, source 0–10000 is 3333 ms long, and `span(3333)` is 9999, so `out` changes by 1 ms. At 1600 %, source 0–1000 becomes 0–1008. At 30 %, source 0–10000 becomes 0–9999 and the clip gets 3 ms shorter.
- For whole clips of 2 to 12 s it happens in about a third of cases at 75 % and 150 %, and two thirds at 300 %.
- The user gets a history entry for a drag that ended where it began.
- *Fix:* "If the snapped edge is where the edge is now, nothing changes." Add a case at 300 %.

**4. M3 and §5: H4 needs M2, but M3 is only "after M1". Certain.**
- "Flash white on the drop" needs `biggest_rises` from `get_beats`, which is M2.
- The fixtures belong to M1 step (e), but "`moments` holds the table" needs a layer that only exists from M2 on, and that may be left out.
- *Fix:* in the stage table, "M3: after M1; H4 needs M2". In §5: "In M1 only the shots' captions are replaced; `moments` is added in M2, if it is built."

**5. M3, §4.3 `dissolve`: the outgoing picture can vanish with a jump. Certain from the formula.**
- The outgoing clip is drawn "as it is" under the incoming one. Where the incoming one doesn't cover it, it stays fully visible to the end and then disappears.
- Example: 16:9 footage into an upright phone video with `contain`. At 60 fps and 500 ms, the sides show the old clip at full strength in the last frame (`p` = 30/31) and black in the next.
- *Fix:* either accept it in the text, or fade the outgoing clip with `1 − p` when the incoming placement doesn't cover it. The second darkens the shared area a little in between.

**6. M3, §4.3 agent's view: `properties_view(const Clip&)` can't show an active transition. Certain.**
- M1 declares it with only the clip. "Only while active and with the active duration" needs `active_transition`, which takes the track's clips, the index and the shortest duration.
- *Fix:* "M3 adds a parameter `const std::optional<ActiveTransition>&`; `get_project` works it out."

**7. M4, §4.4 window: the inspector won't follow the playhead. Certain.**
- `selection()` is to give values at the playhead, but its property only notifies through `selectionChanged`. That is emitted in `refresh()` and `select()` only (`editor_session.cpp:106` and `:137`).
- *Fix:* "`Playback::playheadChanged` also emits `selectionChanged` while the selected item is animated."

**8. Tracking: the index is out of date. Certain.**
- `plans/README.md:7` says `changes-needed` and "Work them in". The plan's own block says `needs-retest`.
- *Fix:* update the row.

### 3. Readiness

| Stage | Verdict | Findings |
|---|---|---|
| M1 | **ready** | 2 and 3 cost little; fix them in the text first |
| M2 | **changes needed** | 1, only for the song test and what depends on it |
| M3 | **ready**, after M1; H4 after M2 | 4, 5, 6 |
| M4 | **ready**, after M3 | 7 |

All stages still wait for the user's confirmation of §6. In T1 to T19 I found no contradiction. T9 has the gap in finding 1, and T13 doesn't mention the effect in finding 5.

### 4. Round 1 check

| # | Status | Note |
|---|---|---|
| 1 | solved | 30,000 random runs of my own never broke the limit |
| 2 | solved | Groups by old end, one ripple each, `stacked_clips`; I traced both directions through `ripple()` |
| 3 | solved | 200 frames for `beeps_48.mkv`, no jump |
| 4 | solved | The stored transition survives the gap between the two operations |
| 5 | solved | `value_at` is in `src/document/`, which both users may include |
| 6 | solved | `mode="add"` never converts stored keyframes back; finding 7 is separate |
| 7 | solved | The clip region covers every scale of a picture, as long as the block's middle is on the canvas |
| 8 | solved | `least` in source ms always gives at least one frame |
| 9 | solved | The bound is now stated per speed; "nothing changes" has the gap in finding 3 |
| 10 | solved | `VideoLayer.speed_percent` |
| 11 | solved | The advice is a parameter of `ripple()` |
| 12 | solved | My prototype finds the beat at 0 |
| 13 | solved | Fields, 2000 ms and the shared `shown_parts` are named |
| 14 | solved | Texts are there for all three operations |
| 15 | solved | The picture at `fA` is asked for, and the dips are covered |
| 16 | solved | One block and set of bindings per drawn text |
| 17 | solved | Stored keyframes stay untouched with `add` |
| 18 | solved in the text | The prompt covers both; whether models follow it is open |

### 5. What I checked

**Correct:**
- **Speed:** the split and cut rows of the speed table, and pieces meeting at the same source time above 24 %.
- **Playback:** `source_frame` (2.5 gives frame 3), both placement examples, the gain of 0.25, and transition frames 143 and 158 with their progress.
- **Transitions:** two windows never meet, and the shortest one has at least two frames.
- **Shake:** the seed, all six values, and that the edges stay covered.
- **Beats:** on a synthetic H1 song, 120 BPM and 180 beats, all within 10 ms. At 174 BPM it takes every second beat, as the plan says.
- **Motion:** single jumps at hard cuts in `cuts.mkv`, which a median of three removes.
- **Code:**
  - The planned includes pass `layers_test.cpp`.
  - Both tool counts are right.
  - `check_params` can handle the new params.
  - `SoundReader` gives silence before 0.
  - `compare.cpp` and `changes_view` pick up new clip fields by themselves.
- **reflect-cpp:** its headers treat a described optional as not required and leave it out when empty. I read this and didn't run it.

**Not checked:**
- Anything that needs a build: shaders, the window, reading an old index.
- 4K playback speed, and the timings for the hour-long file.
- Beats in real music, and whether models pass H1 to H7.
