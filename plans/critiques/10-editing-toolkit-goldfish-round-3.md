# Goldfish review of plan 10, round 3 for the Mac app

**Status of the findings:** all 6 were worked into the plan afterwards. Finding 1 was checked with 24 other generated songs: the old rule named the wrong beat in up to 7, the new one in none. In finding 2, the allowed offset is 80 ms instead of 150, because at fast tempos 150 ms would hide a tracker that is off by a quarter of a beat. No round has reviewed these last changes.

---

## Report

**Reviewed:** working-tree file, git blob `909cece2aa886dd8da09d58a94a44b6e01aa3fcc`, 2026-12-27.
**Scope:** all of M2, plus the recently edited passages in M1, M3 and M4 and the tracking block.

**Overall result: changes needed in one place, M2's `biggest_rises`. There is 1 blocking and 5 minor findings.** The blocking one is a short fix and holds up only M2 step (d) and case H4.

| Stage | Verdict |
|---|---|
| M1 | **ready**: the edited passages are correct |
| M2 | **changes needed, small**: steps (a) to (c) can start; fix finding 1 before `get_beats` |
| M3 | **ready**: finding 3 is a wrong function name |
| M4 | **ready** |

All stages still wait for the user's confirmation of §6.

---

## 1. Comprehension

**M2**
- **Layers:** the index gets four optional layers.
  - `loudness` and `motion` hold one value per 100 ms.
  - `beats` is made only for files without video.
  - `moments` holds captions of the 20 best highlights and may be dropped.
  - Existing projects get the new layers the next time they are open.
- **Tools:** `get_beats` gives beats in timeline time and the strongest rises in loudness ("the drop"). `find_highlights` gives the best places in the library's files, in source time.
- **Operation:** `place_clips` puts up to 200 clips on one track and never moves anything.
- **Song test:**
  - The session writes our own tracker.
  - The user supplies three songs with 60 s of tapped beats each in `data/eval/beats/`.
  - It passes if, for two songs, 90 % of the beats found lie within 50 ms of a tap or of the middle between two taps.
  - Until the files are there, everything but `get_beats`, its prompt section and H1 can be built.
  - If it fails, the session stops and decides on *Beat This!* with the user. The rest goes on.

**Edited passages**
- **M1, `cut_in_word`:** keeps today's plain offset. Clips at another speed are silent and skipped, so the offset is always right. A cut word may still reach past the clip.
- **M1, drags:** if the snapped edge is where it already was, stop before calculating `span`, which could differ by a few ms.
- **M3, `dissolve`:** the outgoing clip stays full under an incoming one that covers the canvas. Otherwise it fades with `1 − p`, so nothing vanishes with a jump.
- **M3, `properties_view`:** gets the active transition as a second parameter, because one clip alone can't tell.
- **M3 and M2:** M3 can be built after M1, but H4 needs `get_beats`. The fixtures carry only shot captions in M1; `moments` joins in M2, if it is built.
- **M4, inspector:** while the selected item is animated, a moving playhead also refreshes the selection.

---

## 2. Findings

### Blocking

**1. M2, §4.2 `get_beats`, `biggest_rises`, with the loudness windows: the tool can name the drop one beat early. Certain (calculated).**
- **Cause 1:** window `i` takes frame `i + 2`, which covers 100 ms before the window and 200 ms after it. Loudness therefore rises about 200 ms early.
- **Cause 2:** the plan doesn't say how a beat's time becomes a window. The tracker reports the beat at 30 s as 29990 ms, so rounding down or to the nearest window gives different answers.
- **Evidence:** I made 12 versions of the §5 song, with accents 1 to 2 times as loud and three click shapes. I ran FFmpeg's `ebur128` and a prototype of the tracker on them.

| Rule | Named the beat at 30 s | Named 29.5 s |
|---|---|---|
| frame `i + 2`, nearest window | 2 of 12 | 10 of 12 |
| frame `i + 2`, rounded down | 10 of 12 | 2 of 12 |
| frame `i + 1`, either rounding | 12 of 12 | 0 |

- **Consequence:** following the text can give `at_ms` 29500 on the plan's own fixture. The beat at 30 s is then left out, because rises must be 5 s apart. H4 wants a cut within 100 ms of 30 s. An agent that splits at the named beat fails; one that takes the nearest cut passes. No M2 test would show it.
- **Fix, layer table:** "Window `i` is `lavfi.r128.M` of frame `i + 1` (the 400 ms from 200 ms before the window's start to 200 ms after it); the last one repeats the last value."
- **Fix, `get_beats`:** "A beat's window is `at / 100`, rounded down, with `at` in source ms. 'After' is that window and the 29 following ones, 'before' the 30 in front of it."
- **Fix, tests:** "`agent_test.cpp`: `biggest_rises` on loudness that rises at a beat names that beat, also if the beat is reported 10 ms early."

### Minor

**2. M2, §4.2 "First step of M2": the song test leaves four small things open.**
- **Which beats count (certain).** "Of the beats found" means the whole song, but only 60 s are tapped. Read literally, a perfect tracker scores 33 % on a 3-minute song.
- **A constant offset (calculated).** People tap slightly early, and wireless headphones add delay. With 15 ms of jitter, a perfect tracker scores 88 to 91 % at an offset of −30 ms, 44 to 49 % at −50 ms and 1 to 2 % at +80 ms. A good tracker could be rejected because of the taps.
- **How to tap and compare.** No tool is named for tapping, and no place for the comparison. `editor-cli analyze <file>` can print the beats once the layer is wired in.
- **Replacing the tracker later (certain).** `has_work` doesn't look at a layer's version. If `beats` reaches projects before the test and the tracker then changes, the old beats stay.
- *Fix:* "Times count from the file's start. Tap in Audacity (label track) or similar, with wired sound. Only beats between the first and last tap count. First take the median difference to the nearest tap off all taps, if it is under 150 ms, and report it. A script in `evals/` compares `editor-cli analyze` with the taps. The app doesn't store `beats` before the test has passed."

**3. M3, §4.3 "The rest of the app", `properties_view`: `track_view` is the wrong function. Certain.**
- `track_view(const Track&, bool main)` in `src/operations/edits/read_tools.cpp` returns a track's own fields and leaves the clips out. `ClipView`s are built in the loop in `get_project`, which also has the document for `min_duration_ms`.
- *Consequence:* a short search for the implementer, no wrong result.
- *Fix:* "…which `get_project` works out from the track's clips."

**4. M2, §4.2 Highlights: near-silent places count as highlights. Certain (calculated); the effect on H1 is suspected.**
- Only score 0 is skipped. I generated one action file. Its three real moments scored 0.95 to 1.11, and 21 more places scored about 0.002, from noise in the encoded tone.
- With three such files and `limit` 20, the agent gets 9 real highlights and 11 with `score` 0.00. H1 fails if one of those is used.
- *Fix:* "skipping … and scores under 0.05".

**5. M3 and §5: what happens to H4 if the beats are late or fail is not said. Certain.**
- M3 step (d) contains H4, which needs `get_beats`, which waits for the user's songs. If the tracker fails, H4 has no way to pass, but "Done when" asks for H1 to H7.
- *Fix:* "If `get_beats` isn't there yet, M3 is built and merged without H4. H4 then moves to the end of M2. If beats are dropped for good, H1 and H4 are too."

**6. Tracking block against `plans/README.md`. Certain.**
- **Stage status:** M1, M3 and M4 say `passed`, but their text changed after round 2. The new `dissolve` rule changes behaviour, and the convention asks for `needs-retest` then. This round settles it, if recorded.
- **Reviewed revision:** `cb619ba` can't be looked up, because the file was never committed in that state (`git cat-file` finds nothing). The same will be true of `909cece`.
- **Blockers:** the open question about `moments` holds up M2 step (e), but is missing in `blocked_by`. The index row doesn't mention the songs.
- *Fix:* commit the reviewed file and name the commit; link this report; add to `blocked_by`: "the user decides on `moments` before M2 step (e)"; add the songs to the index row.

---

## 3. Readiness

**Could M2 start now without follow-up questions?** Mostly, once M1 is built and §6 is confirmed.

| Part of M2 | State |
|---|---|
| (a) `analysis/beats.*` and its unit test | can start |
| (a) song test | waits for the user's songs and taps; settle finding 2 first |
| (b) `loudness`, `motion`, highlights | can start; use the frame from finding 1 |
| (c) `place_clips` | can start |
| (d) `find_highlights` and its prompt part | can start |
| (d) `get_beats` and its prompt section | waits for the song test and finding 1 |
| (e) `moments` | waits for the user's decision |
| (f) H3 | can start after (d) |
| (f) H1 | waits for `get_beats` |

**M1, M3 and M4 remain ready.** M3 can be built after M1; only H4 waits for M2.

---

## 4. Check of the round 2 findings

I read that report only after settling my own findings.

| # | Status | Reason |
|---|---|---|
| 1, song test | solved | Person, folder, format, blocker and what can go on are there. Finding 2 is about details of the comparison |
| 2, `cut_in_word` | solved | The offset stays and `is_silent` clips are skipped; this fits `find_cut_words` |
| 3, edge put back | solved | The comparison comes before `span`, and there is a test at 50 % and 300 % |
| 4, H4 and `moments` | solved | Both dependencies are stated. Finding 5 is the remaining case |
| 5, `dissolve` | solved | The outgoing clip fades if it isn't covered, and a playback row tests it |
| 6, `properties_view` | solved | The parameter is there; only the caller's name is wrong (finding 3) |
| 7, inspector | solved | `selectionChanged` also follows the playhead |
| 8, index row | solved | It says `needs-retest` and matches the plan's block |

---

## 5. What I checked

**Checked and correct**
- **Beats:** a prototype of the described method found 120 BPM and all 180 beats on the §5 song, within 10 ms, the first at 0. On 120 BPM clicks that get louder halfway, it found all 40.
- **Loudness and motion:** with the `ffmpeg` tool, `beeps_48.mkv` gives 200 loudness frames, and a 60 s file gives 600 of each. The filters `ebur128`, `scdet`, `fps` and `aresample` are in our FFmpeg build, and so is `libavutil/tx.h`.
- **Cover art:** a song with a cover picture counts as a file without video (`video_stream` skips it), so it gets beats.
- **Folder rules:** `analysis` and `agent` may both include `footage`.
- **`cut_in_word`, drags, `dissolve`:** compared with `edit_issues.cpp`, `drag.cpp` and the blending formula. I found no contradiction.
- **Inspector:** `selectionChanged` is emitted only in `refresh()` and `select()` today. More frequent signals don't overwrite a field being typed in, because the fields react only to changed values, and the slider ignores updates while pressed.

**For the implementer:** `KeepsFinishedLayersWhenStoppedAndGoesOnFromThere` in `analysis_test.cpp` expects progress only from `shots`. It must change when the new layers arrive.

**Not checked**
- Anything that needs a build: reading an old index with optional layers, shaders, the window.
- Real music, and whether models pass the H cases.
- The timings for the hour-long file.
- The parts of M1, M3 and M4 outside the listed passages. I read them, but didn't review them again.

No repo file was changed.
