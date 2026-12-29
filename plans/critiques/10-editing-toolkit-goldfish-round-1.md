# Goldfish review of plan 10, round 1 for the Mac app

**Reviewed:** [10-editing-toolkit.md](../10-editing-toolkit.md) at `54851c9`, all four stages, on 2026-12-27, by a fresh read-only agent with the plan, the AGENTS.md files and the source. **Outcome:** `changes-needed` for every stage.

**Checked again by the plan's author:** findings 1 and 3 were reproduced (300 random runs per speed and number of cuts: at 50 %, 25 cuts broke the limit in 97 %, and never with the proposed formula; `ebur128` gives 166 frames with one jump, and 200 without a jump after `aresample`). The code read for findings 2 and 4 agrees with them. The rest was not checked again.

**Status of the findings:** all 18 were worked into the plan on 2026-12-27. Findings 4 and 6 were solved in another way than proposed: a transition that doesn't fit stays stored without effect, and `set_keyframes` got a mode that adds.

---

## Report

No repo file was changed. 
**Result:** no stage is ready yet. M1 has two blocking findings, M2 one, M3 one, M4 three. All have short text fixes.

### 1. Comprehension

The app can only cut, move and title clips. This plan adds the rest of an editing toolkit in four stages. The user and the agent get it through the same operations, and its test is an edit of action footage to a song.

- **M1:** a clip gets optional fields for speed, volume, mute, sound fades, opacity, scale, position, rotation and fit. Absent means "as today", so old projects don't change. One operation, `set_clip_properties`, sets them on many clips. Values are whole percents, and the params struct is the only registry. A clip with a speed stores its timeline length, so splits and cuts work in timeline time. Such clips are silent, and a speed change always ripples.
- **M2:** four index layers: loudness, motion, beats (our own tracker, audio-only files, tested on real songs first) and moments (captions of highlights, possibly dropped). It adds the tools `get_beats` and `find_highlights`, and `place_clips`, which places many clips and never moves others.
- **M3:** a transition is a field on the incoming clip: dissolve, dip to black or white, or audio crossfade. Missing footage is held as a still picture. After each operation `tidy` shortens or removes transitions that no longer fit. Brightness, contrast, saturation, warmth and a deterministic shake are more clip properties.
- **M4:** keyframes for opacity, scale, x, y and volume. Clips store them in source time, texts from their own start. The operation takes timeline times. An animation replaces the constant value.

Preview and export share `src/playback/`, so they can't differ.

**Out of scope:** sound at other speeds, ramps, reverse, manual crop, dragging on the preview, stacked effects, blend modes, looking at the edited picture, automatic loudness.

Before opening source I had four main questions:
- Do rounding errors add up over many splits?
- What happens to stacked clips in one speed call?
- Who evaluates keyframes for the agent's view?
- What happens to keyframes outside a split piece?

All four became findings (1, 2, 5 and 6).

### 2. Findings

#### BLOCKING

**1. M1, §4.1 "Speed geometry" and "Invariants": ordinary cuts break the length invariant. Certain.**
- `piece` rounds each new source edge up on halves, and the error adds up in the right-hand piece. The limit is `300 + speed`.
- At 50 %, successive cuts at odd distances give errors of 50, 100, … 350, 400. The 8th cut exceeds 350, so `validate_document` throws and the edit is refused.
- I simulated `remove_ranges` from left to right on a long clip at 50 %. It failed in 5 % of runs with 10 ranges, 98 % with 25, and 100 % with 50.
- Splitting on frames (every 7, 20 or 31 frames, at 30 or 60 fps) failed at the 12th split.
- The claim "the length stayed within that limit" (60,000 random clips) is therefore wrong for left-to-right cuts, which is how `cut` works (`remove_ranges.cpp`).
- *Fix:* work each new edge out from both ends of the clip: `source_at(t) = divide((in + out) * 100 + (2 * (t - start) - duration_ms) * speed, 200)`, limited to the source range. In the same simulations the error never passed 50, and nothing failed with up to 100 ranges. The table's examples stay the same. Add a case with 30 odd cuts at 50 %.

**2. M1, "Order" and "Speed always ripples": several stacked clips in one call go wrong. Certain (traced through `ripple()` in `common.cpp`).**
- *Slower:* c1 on Main at 0–10 s and c2 on a sync-locked track above at 0–10 s, both to 50 %. c1 moves later items by 10 s. c2 still has its old end at 10 s, so everything from 10 s moves another 10 s. This leaves a 10 s gap on Main.
- *Faster:* c1's negative ripple finds c2 in the range and fails with `ripple_blocked`, although c2 is in the same call.
- The tool description tells the agent to put all such clips in one call.
- *Fix:* define one ripple per moment in time. For example: set all lengths first; take the given clips by old end; for clips with the same old end and the same change, ripple once with all their tracks as `edited`. Otherwise reject overlapping clips on different tracks with a rule of its own. Add cases for both directions.

**3. M2, `loudness` row: windows are wrong after a hole in the sound. Certain.**
- "Window `i` is frame `i + 2`" assumes frames without gaps. `ebur128` on `tests/fixtures/media/beeps_48.mkv` (20 s) gives 166 frames, and its timestamps jump 3.3 s at frame 44. Every later window is 3.3 s off.
- The repo already handles this for speech with `aresample=…:async=1` (`sound_parts.cpp`).
- *Fix:* use `"aresample=async=1:first_pts=0,ebur128=metadata=1"`. With it I got 200 frames and no jump. Add this file to the loudness test.

**4. M3, "Upkeep": dragging a clip's left edge deletes the next clip's transition. Certain from the code.**
- Without ripple, `clip_drag` sends two operations: trim then move, or move then trim (`drag.cpp`, end of `clip_drag`). `tidy` runs after each one in `apply_operation`.
- Between the two there is a gap before the next clip, so its `transition_in` is removed. The final position has no gap, but the transition stays lost. This affects every such drag of more than a frame.
- *Fix:* the drag must not pass through that state. Either give `trim_clip` an option that keeps the right edge, so the drag is one operation, or run the transition part of `tidy` once at the end of `apply_group` and `replay_group`. The second option also needs the same rule in `apply_one`. Add a case to `timeline_test.cpp`.

**5. M4, keyframe values are needed where `src/playback/` can't be included. Certain.**
- `value_at_start` and `value_at_end` belong to `properties_view` in `src/operations/`. The inspector shows the value at the playhead from `src/app/`.
- The evaluator is planned in `src/playback/animation.hpp`. `layers_test.cpp` allows `operations` only `document`, and `app` has no `playback`.
- *Fix:* put it in `src/document/animation.hpp/.cpp`.

**6. M4, `setKeyframe` "builds the whole list from the stored one": this fails or changes the animation. Certain.**
- Both pieces of a split keep all keyframes, and trims leave them too. `set_keyframes` accepts only times inside the item.
- Sending the stored list gives `keyframe_outside_item`. Leaving the outside ones out changes the curve at the clip's edge.
- Texts have the same problem: after shortening or trimming one, keyframes can lie past its end.
- *Fix:* say that the inspector sends the keyframes inside, plus one at each edge that has keyframes beyond it, with the rounded value there. State what happens to `ease_*` segments cut this way. Alternatively let the operation keep outside keyframes.

**7. M4, text painting: the cached picture depends on something not in its key. Certain.**
- The picture is clipped to "the canvas divided by the scale", but only the size `2^ceil(log2(scale))` joins the key of `text_part`. A picture painted at scale 0.95 is reused at 0.55, where letters outside the smaller clip are missing.
- *Fix:* clip to the canvas divided by the smallest scale that uses this size, which is half the size. Clip around the block's middle.

#### MINOR

**8. M1, drags: "limited as today" is unclear with a speed. Certain.** Today's limits mix source and timeline ms. At 50 % and 60 fps, clamping to the shortest length gives `floor(17 × 0.5) = 8`, so 16 ms. `trim_clip` then rejects the drag instead of stopping it. *Fix:* limit the source length to at least `ceil(shortest × speed / 100)`.

**9. M1, drags: "up to 5 ms" is wrong. Certain.** It is up to 9 ms at 10 % and 6 ms at 17 %. *Fix:* "up to 9 ms".

**10. M1, preview look-ahead: `current()` doesn't know the speed. Certain.** `VideoLayer` has no such field. *Fix:* name it, for example `int speed_percent = 100` in `VideoLayer`.

**11. M1, message: `ripple_blocked` advises `remove_ranges`. Certain.** That makes no sense for a speed change (`common.cpp`). It will be common, since any long sync-locked clip on another track blocks a faster speed. *Fix:* for this operation, name only `sync_lock`.

**12. M2, beats: a beat at 0 is lost. Certain (prototype).** The first frame has no frame before it, so its strength is 0 and it is dropped. On the H1 song I got 179 beats, the first at 500 ms. The prompt says to start every clip at a beat, so H1's video would start with 0.5 s of black. *Fix:* "before the first frame counts as silence".

**13. M2, open details. Certain.**
- The fields of `biggest_rises` are not listed. *Fix:* `at_ms`, `clip_id`, `rise`.
- The `min_gap_ms` for `moments` is missing. *Fix:* 2000.
- `on_timeline` "as in `search_footage`" needs `shown_parts`, which is private in `search.cpp`. *Fix:* say to share it.

**14. M2 to M4, user texts are missing. Certain.** Only M1 gives texts for `describe_operation` and `plain_message`. *Fix:* add them for `place_clips`, `set_transition`, `set_keyframes` and their rules.

**15. M3, preview: which picture to prepare. Certain.** `prepare_upcoming` asks for the picture at the clip's start. With a transition it must be the one at `fA`. *Fix:* say so; the text only mentions opening earlier.

**16. M4, two equal texts at once. Certain, but rare.** Same text and style share one `TextPart` and so one uniform block. With different opacities both get the last one. *Fix:* one block per drawn layer.

**17. M4, keyframes on fast clips move slightly. Certain.** At 300 %, source 1000 becomes timeline 333 and then source 999. Each keyframe can move up to 1 ms the first time the list is rebuilt. *Fix:* accept it in the text, or keep the stored time if its timeline time is unchanged.

**18. §5, evaluations. Suspicions.**
- *H1:* the nine highlight ranges of 3 s add up to 27 s, but the video must be 45 s. The agent must extend or repeat clips, and the prompt doesn't say so.
- *H7:* it passes only if the 90 s song ends at 45 s, which the request doesn't ask for. "The last 3 seconds" could also mean the song's own end.
- *Fix:* add a sentence to the prompt for each, or loosen the check.

### 3. Readiness

| Stage | Verdict | Blocked by |
|---|---|---|
| M1 | changes needed | 1, 2 (8 and 10 would also raise questions) |
| M2 | changes needed | 3; step (a), the beat tracker, can start after 12 |
| M3 | changes needed | 4 |
| M4 | changes needed | 5, 6, 7 |

**Proposals T1 to T19:**
- T3 relies on the claim refuted in finding 1. The idea itself holds with the new formula.
- T5 is underspecified for several clips (2).
- T14 has an unwanted effect with drags (4).
- T17 and T18 leave keyframes outside the item open (6).
- I found no inconsistency in the others.

### 4. Checked

**Correct:**
- All five rows of the speed table, `source_frame` (2.5 gives frame 3), and the placement and `cover` examples.
- Transition frames 143 and 158 with progress 1/16 and 0.5, and the gain of 0.25.
- The seed and all six shake values.
- The names, signatures and current behaviour of the code M1 touches, line 15 of the prompt, and the two tool counts in the tests.
- `compare.cpp` and `changes_view` pick up new clip fields by themselves.
- `SoundReader` gives silence before 0, and `source_frame` holds the last picture.
- The motion filter shows the jump at hard cuts, and the median removes it.
- The beat method found 120 BPM on a synthetic version of the H1 song, with every beat within 20 ms.
- The planned includes pass the layer test, except finding 5.

**Not checked:**
- The two reflect-cpp claims tested on 2026-12-26, because I built nothing.
- Beats on real music, the timings for the hour-long file, playback speed in 4K, and shader output.
- Whether models pass H1 to H7.
