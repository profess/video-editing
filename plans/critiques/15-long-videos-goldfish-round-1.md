# Goldfish review of plan 15 (long videos), round 1

| Field | Value |
|---|---|
| Plan | [15-long-videos](../15-long-videos.md) |
| Date | 2026-12-25 |
| Reviewed revision | uncommitted; SHA-1 of the file `8fa2a7cc3468a4092ffbd22e655641636cd28c62` |
| Scope | the whole plan |
| Reviewer | a new subagent without the design discussion |
| Verdict | **changes needed**: 1 blocking, 13 should fix, 7 nits |
| Resolution | **1 is fixed** in §4.3 and §4.9: no `first_pts`, the sink pads the start by the first frame's time. Replayed with 16, 44.1 and 48 kHz, PCM and AAC, with and without a hole, from 0, 10.5 and 13 s. Its test covers the first half of 17. The others are open |

The report follows as the reviewer wrote it.

**Scope:** `desktop/plans/15-long-videos.md`, SHA-1 `8fa2a7cc3468a4092ffbd22e655641636cd28c62`, same at start and end. All steps, A to E. 2026-12-25.

## Method, and what was not checked

I read these first:
- the spec, and the root, `desktop/` and per-folder AGENTS.md files
- plan 14, the baseline results, the end of DECISIONS.md, and the start of plan 18

I wrote down my understanding and questions before opening any code. Then I checked claims against `desktop/src`, `desktop/tests`, `backend/scripts`, whisper.cpp 1.8.6 and the FFmpeg n9.1 source that vcpkg uses.

I ran small experiments outside the repo:
- FFmpeg's resampler after a seek
- `scdet` restarted in the middle of a file
- how macOS thread priority is inherited
- `spread_order`, the outline's length and step B's times, as arithmetic

The FFmpeg experiments used Homebrew's FFmpeg 9.1, not the app's own library.

**Not checked:**
- plans 12 and 13 in full
- anything with a real speech or language model
- real footage
- QML behaviour in a window
- building or running the project's tests
- the baseline's own numbers

## Comprehension

**What and why.** The app fails on an hour of footage or hundreds of clips in three ways:
- the agent's prompt and tool results overflow
- an index layer is lost unless it finishes
- finding shots in 4K is slow

**How, by step:**
- **A:** Layers can be partly done. The transcript grows in parts of about 1 minute, cut at quiet points. Captions grow shot by shot without a cap. The transcript runs beside shots and captions. Live text is for display only.
- **B:** Shot detection compares keyframes first and decodes fully only where they differ. If more than half the file would need decoding, it reads everything.
- **C:** Large projects give the agent a bounded outline of footage and project, plus `get_clips`.
- **D:** `cut_silences` and `cut_fillers` compute ranges in the app and record ordinary `remove_ranges` operations.
- **E:** Measure playback, window and export, and fix only what misses its target. Zoom, ruler steps and hour times are built in any case.

**Order.** C comes before D. The author proposes A, C, D, B, E.

**Excluded:** a better speech model, speaker names, embeddings, summaries by a model, proxies, server indexing, a transcript panel.

## Findings

### Blocking

**1. §4.3: the `first_pts` formula is wrong after a restart.**
- **What's wrong:** The spec says `first_pts=<from_ms × 16>`, which counts output samples. FFmpeg counts this value at the **input** rate.
- **Evidence:** Read in source: `libswresample/swresample.c:299-304` sets `outpts = firstpts_in_samples * out_sample_rate`, in units of 1/(input rate × output rate). Replayed with 48 kHz sound from 10 s on:

| `first_pts` | Silence added at the start | Length of the remaining 10 s |
|---|---|---|
| 160000 (the spec) | 6,671 ms | 16.7 s |
| 480000 (`from_ms` × 48) | 4.6 ms | 10.0 s |

- **Scenario:** The app closes at 24:00 of a 48 kHz file and continues later. 16 minutes of silence are inserted, and every later word is 16 minutes late. A fresh start (`from_ms` = 0) hides the error, and so does a 16 kHz test file.
- **Fix:** Use `from_ms × input rate / 1000`. The caller doesn't know that rate today, so either pass it in, or resample first and fill holes in a second `aresample` whose input is 16 kHz. Another way is to place samples by `frame.pts` in the sink. Require a 44.1 or 48 kHz file in the unit test.

### Should fix

**2. §4.4: the last save when closing never arrives.**
- **What's wrong:** The spec has `caption_shots` call `on_change` once when stopped, because "the app loses unsaved captions when it closes". That call is queued to `Indexer`. `~Indexer` (`indexer.cpp:44-47`) sets the flag and blocks the UI thread in `waitForDone()`. Qt then discards events still queued for the destroyed object.
- **Evidence:** Read in source; the discarding is known Qt behaviour, not run.
- **Scenario:** Closing 9 s after the last save loses those captions although the code "saved" them. A transcript part that finishes during the wait is lost too. The goals in §1 still roughly hold, because of the 10 s interval.
- **Fix:** Say that the destructor delivers its queued calls after waiting (the session still exists then, `app_controller.hpp:72-77`), or that the thread leaves its last state for the destructor to store. Otherwise drop the extra call.

**3. §4.4: thread priority is not inherited, and the fallback breaks the speed target.**
- **What's wrong:** The spec leaves open whether FFmpeg's threads take over the class. They don't: a plain thread started by a `UTILITY` thread runs at `DEFAULT`. The fallback is then 2 threads. The baseline needs 855 s of processor time for 10 min of 4K60, so 2 threads need at least 428 s, against 231 s today. That is about 43 min per hour.
- **Evidence:** Replayed with a small C program; the time is arithmetic.
- **Also:** The four caption workers are started inside `caption_shots`, whose new signature has no `on_thread`. They would run at normal priority.
- **Scenario:** After step A, shots of 4K footage take almost twice as long, against "no slower than today otherwise".
- **Fix:** State the result, choose between speed and yielding to playback, and adjust §1. Pass `on_thread` to `caption_shots`.

**4. §1 and §4.5: step B misses its own targets.** Per minute of 4K60, from the baseline's numbers:

| Case | Time | Against today |
|---|---|---|
| Today | 24.7 s | |
| Keyframes, then everything in software | 28.8 s | 17 % slower |
| Keyframes, then everything with VideoToolbox | 37.0 s | 50 % slower |

- **What's wrong:** §4.5 says VideoToolbox "takes about as long as today"; it is 33 % slower even without the keyframe pass. "Under 10 min per hour" holds only if less than about 24 % of the file is decoded fully. Up to half is allowed, which gives about 16 min.
- **Evidence:** Arithmetic.
- **Fix:** Allow for this in the target, define "clean cuts" as a share of the file, and lower the limit of one half if 10 min matters. The keyframe pass could also stop early once half the file is already chosen.

**5. §4.5: each stretch can invent a cut at its second frame.**
- **What's wrong:** `scdet` scores a frame by the smaller of its difference and the *change* in difference. The previous difference is 0 when a stretch starts, so fast steady motion looks like a cut.
- **Evidence:** Read in `vf_scdet.c` (`get_scene_score`) and replayed on an extreme synthetic pan. In all 7 restarts there was a cut 33 ms after the start.
- **Scenario:** A fast pan begins a stretch. A false cut is stored and survives if the next one is at least 1 s away. A change of threshold can't remove it.
- **Fix:** Start each stretch one keyframe earlier and ignore cuts found before its real start. This also covers `run_filters` dropping the first keyframe when its time was rounded up to a full ms.

**6. §4.7 (D): the new limit of 100 breaks two fixtures, and old texts contradict the new tools.**
- **Fixtures:** "too many silences" and "too many fillers" in `agent_views.json` expect 500 ranges, and `agent_test.cpp` compares the exact text. The spec only allows for a missing `total`. `tests/AGENTS.md` forbids regenerating them.
- **Tool descriptions:** `get_silences` says "pass these ranges unchanged to one remove_ranges call", `find_fillers` says "Cut them with one remove_ranges call", and `remove_ranges` says "Use it for cutting silences, filler words". `OffersTheWebAppsTools` requires these texts to stay identical.
- **Prompt:** The rule "To remove one or more time ranges (silences, filler words, a section), use remove_ranges…" isn't in the table of changes.
- **Evidence:** Read in source.
- **Scenario:** The implementer meets red tests that a standing rule forbids changing, and the model reads opposite instructions.
- **Fix:** Name the two fixtures and how they are now compared. Say whether the three descriptions may differ from the web app's. Add the prompt rule to the table.

**7. §4.7 (C): with an outline, the prompt still tells the agent to use lines that aren't there.**
- **What's wrong:** `kSeeingWithFrames` says "find the candidate SHOT in the log" (`system_prompt.cpp:18`). The B-roll rule says to look up "the SAID line". An outline has neither. The outline's own hint leaves out `get_asset_footage`, the only tool that lists shots and whole sentences.
- **Evidence:** Read in source.
- **Scenario:** In "put B-roll over the part where I say…" at 47 min, `get_transcript` returns words without sentence limits, so the agent guesses the line.
- **Fix:** Give the two rules a version for outlines (search, then `on_timeline`), and name `get_asset_footage` in the hint.

**8. §4.7 (C): `project_outline` drops the project's settings.**
- **What's wrong:** The listed content is `duration_ms`, `tracks` and `note`. `get_project` also returns `settings` (canvas size and frame rate), which appear nowhere else in the prompt.
- **Evidence:** Read in `read_tools.cpp:53-60` and `system_prompt.cpp`.
- **Fix:** Add `settings`, and say that only `timeline`, `clips` and `texts` are left out.

**9. §4.2: `partly` can't tell the layers apart.**
- **What's wrong:** It maps a filename to finished sentences for all layers. `note_transcript` should add "these texts", and must know whether the transcript is complete before it says "no speech found".
- **Evidence:** Reasoned from the given type and `transcript_tools.cpp:27-34`.
- **Scenario:** `find_fillers` on a file with a complete transcript reports `partly_indexed: 180 of 412 shots described`, and the agent tells the user its edit is incomplete.
- **Fix:** Store layer and text, as `pending` does with `waiting_for(layer)`.
- **Also missing:** the wording of the library summary for a partial transcript that has sentences.

**10. §4.3: one short sound can fix the language of the whole file.**
- **What's wrong:** Today the language comes from the first 30 s of *speech*. In parts, it is fixed by the first part with any speech.
- **Evidence:** Read in `transcript.cpp` and `whisper.cpp:6819-6835`; the effect is reasoned.
- **Scenario:** The first minute is quiet except for one "Hm". Whisper guesses Norwegian, and the remaining 59 minutes are transcribed as Norwegian, also after a restart. §6 calls this "as today", which isn't so.
- **Fix:** Keep "auto" until a part with, say, 10 s of speech and some text has been transcribed.

**11. §4.6: the rule for giving up has two bad ends.**
- **Files whose picture ends early:** A missing frame (`FrameUnavailable`) counts as a failure. In a replay with 360 shots and a picture for the first eighth, 8 failures in a row came at the 21st request. The layer fails, and each retry can fail the same way.
- **Few shots left:** 405 of 412 shots are described and the network goes away. All 7 remaining fail, 7 is less than 8, and the layer becomes `ready` with gaps that are never filled.
- **Evidence:** Replayed as arithmetic (first), reasoned (second).
- **Fix:** Count only failures of the model. Set the layer to `failed` if every request of this run failed that way, also with fewer than 8.

**12. §4.9: G2 can fail whatever the agent does, and the baseline's hour can't be made again.**
- **G2:** `check_fillers` requires every filler in `truth.json` to be cut. The index is cached, so one of 40 fillers missed by Whisper fails all 5 runs. The baseline's best word match is 88 %.
- **The hour:** §1, §4.8 and the check by hand in step A need `hour.mp4` and its script. I found no generator or name for them in the repo's scripts or `data/eval`.
- **Evidence:** Read in `eval_footage.py`; the G2 result is reasoned.
- **Fix:** For G2, check the fillers that the index contains, and report the missed ones separately. Use `long.mp4` in place of the hour and keep its script, or commit the generator.
- **Also:** Say that `long.mp4` belongs to step A, that the checks must stop reading `t["talk"]`, and how G6 builds its starting document. `Case` has no field for that.

**13. §4.6 and §5: 15-a is needed before step A and decided by step A.**
- **What's wrong:** §5 says 15-a needs the user first. §4.9 says the first measurement of step A decides it.
- **Fix:** Say what is built meanwhile, for example "no cap; measure on `long.mp4` first, and stop if an hour takes longer than X".

**14. §4.1: the file table is out of date.**
- `kMaxRepeatedItems`, `created_ids`, the answer to `get_project` and the calls of tools are in `src/agent/tool_runner.cpp`, which the spec never names. It names `agent_loop.cpp` instead.
- Also missing:
  - `CMakeLists.txt` (line 72 names `system_v3.md`)
  - `perception_specs.hpp`
  - `src/operations/describe.*` for the hour format
  - the evaluation scripts
- **Evidence:** Read in source.
- **Fix:** Correct the table.

### Nits

**15. §4.7: `except` should compare spellings as `is_filler` does.** That function collapses repeated letters ("hmmm" becomes "hm"). With "normalized text", `except: ["hmm"]` would not protect "Hmmm". Read in `tokens.cpp`.

**16. §4.3: the 20 ms grid contradicts itself.** Windows of 300 ms that start on multiples of 20 have their middle 10 ms off that grid, yet the start must be a multiple of 20. Say that the middles lie on the grid.

**17. §4.9: two tests can't pass as written.** After a seek, the first few ms differ from a full read (4.6 ms of silence in my replay, even with the right `first_pts`). Random "constant noise" doesn't return the mark itself, only equal windows do.

**18. §4.3: a change of sound format inside a file repeats the padding.** `run_filters` builds a new filter chain with the same `first_pts`, so silence for all the time since then is added again. Rare, mostly `.ts`. Reasoned from `media_file.cpp:201-205`. Placing samples by `frame.pts` solves this too.

**19. §4.3: who holds the corrected words?** `transcribe` returns and passes on uncorrected sentences, while `analyze` corrects each part. Say that `analyze` keeps its own list and ignores the returned one.

**20. §4.9: say what replaces the test that uses `on_layer`.** `KeepsFinishedLayersWhenStoppedAndGoesOnFromThere` depends on it, as `OnlyTheFirst200ShotsAreCaptioned` depends on the cap.

**21. Plan 18 is not mentioned.** It moves `desktop/` to the top and `backend/scripts/` to `evals/`. One sentence about which comes first would help.

## What holds up

- The claims about whisper.cpp 1.8.6 are right: `new_segment_callback` has the described loop error, and `encoder_begin_callback` runs before each window, after the previous one's words are aligned.
- `covered_ms` needs no new file format, and `running` is already treated as unfinished.
- Splitting bulk cuts from the end backwards is correct with `remove_ranges` and `ripple`. Undo, history and the review card need no change.
- `spread_order` gives the stated order. The outline stays within 12,000 characters at 60 characters per text (about 10,900 for 50 lines, before the notes about indexing).
- `scale_vt` is in the FFmpeg that the app is built with.
- The new includes fit the table in `layers_test.cpp`.

## Readiness

| Step | Start now? | (a) Open for the user | (b) Gaps in the spec |
|---|---|---|---|
| A | No | 15-a; 15-e (order) | 1, 2, 3, 9, 10, 11, 13; smaller: 16 to 20 |
| B | After small fixes; its check on real footage comes first | 15-e | 3, 4, 5 |
| C | After small fixes | 15-b, 15-e | 7, 8, 9, 14; G-cases: 12 |
| D | After small fixes | 15-c, 15-e | 6, 12, 14, 15 |
| E | Yes for zoom, ruler and times; the measurements need a test hour | 15-d, 15-e | 12 (the hour), 14 |

## Verdict: changes needed

The design is clear and mostly fits the code. One error is blocking: the `first_pts` formula shifts every word after a restart. The other findings can be fixed in the text without changing the design, except 3 and 4, where the speed targets for shots need a decision. A second round limited to §4.2 to §4.7 and §4.9 should be enough.
