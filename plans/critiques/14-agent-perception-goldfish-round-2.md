# Goldfish review of plan 14, round 2

| Field | Value |
|---|---|
| Plan | [14-agent-perception](../completed/14-agent-perception.md) |
| Date | 2026-12-22 |
| Reviewed revision | uncommitted; SHA-1 of the file `cf0c7429e5d07a39a9ce2765720a9a1543be4f8c` |
| Scope | whole spec, steps A to E, and the findings of [round 1](14-agent-perception-goldfish-round-1.md) |
| Reviewer | a new subagent without the design discussion |
| Verdict | **changes needed**: 1 blocking, 4 should fix, 5 nits |
| Resolution | all 10 findings worked into the spec on 2026-12-22; to be checked in round 3. Finding 1 is solved differently than suggested: word starts are corrected once, in the analyzer (§4.2a), not in `find_retakes`. Checked on the C++ index of `talk.mp4`: 4 lost words before, 0 after |

The report follows as the reviewer wrote it.

**Reviewed file:** `/Users/markseeliger/Desktop/Coding/video-editing/desktop/desktop/plans/14-agent-perception.md`, SHA-1 `cf0c7429e5d07a39a9ce2765720a9a1543be4f8c` (unchanged at the end of the review).

**Method:** read-only, with no build and no model runs. I replayed the phrase, similarity, silence and cut-range rules of §4.6 in a scratch script. The inputs were:
- `data/eval/talk.index.json`;
- a real C++ index of the same `talk.mp4`, compared byte for byte;
- hand-made word lists that imitate Whisper's stretched words.

I checked the other rules by hand against the source and index data. The C++ index was a leftover at `/private/tmp/claude-501/s/961379862137/scratchpad/e2e/data/eval/`. Its transcript and silences are real. Its captions are fake ("A test shot."), so I could not check L1's caption claims with it.

## Comprehension

- **Library (step C):** two read-only tools and a short summary let the agent read every file's stored index in source times. A layer that can't be read is "not indexed yet", "none" or "unknown: indexing failed".
- **Checks (A, then D):** plain code finds four kinds of mistakes and keeps only those the run introduced. From step D the model gets one round to fix or explain them. The earlier result is returned if that round fails, adds issues, reverts everything or changes the length too much.
- **Retakes (function in A, tool in E):** transcript phrases are compared, similar takes grouped, and each take gets a range to cut. The tool is built only if a real recording passes the test.
- **Brief and shorter edit results (C):** the brief is project text outside the document and its undo history. Edit results shrink above 30 items.
- **Order:** A and B leave the model's input unchanged, so the baseline stays comparable. C to E wait for plan 13 stage 7.

## Findings

### Blocking

**1. §4.6: after silences are cut, the retake rules lose the first word of clips and leave audible remains.** *(source, replayed)*

The spec says `find_retakes(track, footage)` "works on timeline times", and splits at clip changes because "without this, retakes would disappear once the silences have been cut". The natural input is `map_to_timeline`, which keeps a word only if its **stored** midpoint is inside the clip (`src/footage/footage.cpp`, `add_sentences`). Words after a pause are stretched back into it, so once the pause is cut, their midpoint is outside every clip. `spoken_start` comes too late, because the word and the silence are already gone from the timeline.

In the C++ index with silences cut, the first word after a pause is lost in **4 of 4** clips:

| Word | Stored | Midpoint | Clip starts at |
|---|---|---|---|
| Um, | 3620–4140 | 3880 | 3961 |
| The | 8140–8660 | 8400 | 8569 |
| Okay, | 14740–15260 | 15000 | 15004 |
| And | 23460–23980 | 23720 | 23861 |

What goes wrong:
- **Start of the range:** the "Okay so" take gets `cut_start` 11120, but its clip starts at 10764. Cutting it leaves 356 ms of "Okay". For "The first one…" 99 ms are left.
- **Lost retake:** "so today [700 ms] so today we're going to look" is found before the silence cut. Afterwards the second phrase is "today we're going to look", and no pair is found.
- **End of the range:** the silence that marked the end of the sound is gone too, so the range stops at the last word's end. This leaves 240 ms after "tricks." and 136 ms after "faster.". Pieces under 200 ms are themselves new `short_clip` issues.

"Cut the silences", then "remove the repeated takes" is the order the rule was written for. T1 runs on uncut material, so it can't catch this.

**Fix:**
- Let `find_retakes` take the `FootageIndexes`, and work out `spoken_start` and the end of the sound in **source** time, per file.
- Decide which clip a word belongs to by the midpoint of its corrected range. Only then convert to timeline times.
- If the sound's end is at or past the clip's end, the range ends at the clip's end.
- Leave `map_to_timeline` alone, because `agent_views.json` checks it.
- Add unit tests with a stretched first word after silences were cut, and with the range's end there.

### Should fix

**2. §4.6, step 2: "the one that ends earliest counts" is undefined for some inputs and wrong for others.** *(docs, computed)*
- **Undefined:** "the best camera is free" against "the thing I always tell people is the best camera is free". All longest matches end at the same token, but they can start at the first "the" (stretch 12) or the second (stretch 5). The limit is 7.5, so the result depends on the implementation.
- **Wrong:** "we go to the beach" against "we go out to eat near the beach and then we go to the beach". The match that ends earliest has stretch 8 and fails, although an exact match with stretch 5 follows.
- **Fix:** use the match with the shortest stretch in the longer phrase, and the earliest one among equals.

**3. §2.2 and §4.8: step B needs saved results from an evaluation the spec never changes.** *(docs and source)*
- Step B is "both evaluations and the demo chain … with documents and issues saved". `eval_agent.py` is in neither §4.1 nor §4.8. It keeps only pass, time and note.
- The demo chain has its own `run_chain` and `ChainRun`, so "every run" and `<case>-<run>.json` don't clearly cover it.
- **Fix:** add `eval_agent.py` to both lists, or limit saving to `eval_footage.py`. Name the chain's files, for example `C1-<run>.json`.

**4. §4.8: L1 depends on a caption model that §4.9 says is no longer listed.** *(docs and source)*
- L1 needs captions for `event` and `plain`. No `*.desktop-index.json` exists in `data/eval`, so they will be made anew. The default `LLM_VISION_MODEL` is `gemma4-12b`, in `main.cpp` and `config.py`.
- If captioning fails, `build_layers` raises an error, and every footage case stops, including step B's baseline.
- **Fix:** name a working caption model as a prerequisite of step B. Before running L1, check that shot 1's caption mentions the white square.

**5. §4.5: how existing project files get the brief column is not said.** *(docs and source)*
- Plan 13's rule only says that newer formats are refused. `ProjectFile::open` has no upgrade step, and `kFormat` is 1.
- Raising the number without an upgrade leaves old files without the column, so reading the brief fails.
- **Fix:** "Opening an older file adds the column with `ALTER TABLE` and raises `user_version`, in one transaction", with a test.

### Nits

**6. §4.6, step 5:** "any 'um' in it" holds only if the "um" is a phrase of its own. In the C++ index "Uh," ends 380 ms before "it", under the 400 ms limit. The next phrase then starts at "Uh,", which stays in. End the range at the next phrase's first word that isn't a filler, or drop the claim. *(replayed)*

**7. §4.8, R2:** the leftover is about 33 ms with the desktop's index (28834 to 28867), not 23 ms. The reasoning still holds: the shortest clip is 34 ms at 30 fps and 17 ms at 60 fps. *(source)*

**8. §4.3:** the spec doesn't say whether `issues` is filled when a run fails and `so_far` is returned. *(docs)*

**9. §4.8:** the scripts write reports to `plans/results/`, but the spec wants `desktop/plans/results/14-<step>-<date>.md`. Say whether the script or a person writes it. Two runs on one day would also overwrite `data/eval/runs/<date>/`. *(source)*

**10. §4.2:** the summary examples shorten the asset id ("asset 3f…"). Say that the full id is written, since `get_asset_footage` needs it. *(docs)*

### What holds up

- **Retakes on uncut material:** all three pairs in the `retakes.mp4` script are found, with no wrong ones, and each cut range covers its take. The other §4.8 examples also behave as intended: a filler in between, a line with a pause, three takes, 60 s without speech, and the two lines that aren't retakes. `talk` gives no false pairs.
- **Search:** "this week", "?!", "okay so" and "white square falls" give the intended results.
- **R1:** 5000 ms is 240 and 120 ms from the ends of "we're" (4760–5120) in the C++ index, so it is reported.
- **R2:** it fails without the review and passes once the leftover is removed.
- **L2:** using the found sentence unchanged misses 210 ms, within the 250 ms allowed. It is close.
- **B1:** cutting silences alone leaves about 22 s, so the brief is really tested.
- **Existing code:** the claims I checked are true, including the prompt quotes, what `agent_runs.json` is used for, the `footage` table and `map_to_timeline` with a temporary clip.
- **Decisions:** nothing in the detailed text contradicts §5.

## Round 1 findings

| # | Status | Reason if not resolved |
|---|---|---|
| 1 | resolved | |
| 2 | resolved | |
| 3 | resolved | |
| 4 | resolved | |
| 5 | resolved | |
| 6 | resolved | |
| 7 | resolved | |
| 8 | partly | `eval_agent.py` and the demo chain's files are not covered (finding 3) |
| 9 | resolved | |
| 10 | resolved | |
| 11 | partly | Phrases split at the cut, but the word after it is lost, so some retakes still disappear and others are cut incompletely (finding 1) |
| 12 | resolved | The reported example no longer matches. The new stretch rule needs a better tie rule (finding 2) |
| 13 | resolved | |
| 14 | resolved | |
| 15 | partly | Correct on uncut material. After silence cuts the range starts late and ends early (finding 1) |
| 16 | resolved | |
| 17 | resolved | |
| 18 | resolved | |
| 19 | resolved | |
| 20 | resolved | |
| 21 | resolved | |
| 22 | resolved | |
| 23 | resolved | |
| 24 | resolved | |
| 25 | resolved | |

**Problems the fixes introduced:** finding 2 (from the fix for 12), finding 6 (from 13), and the early range end in finding 1 (from 15).

## Readiness

| Step | Ready | Open questions |
|---|---|---|
| A | **No**, only because of retakes. Search, summary and issues can start | Does `find_retakes` work on source or timeline words, and which clip gets a stretched word (1)? Which of several equal matches counts (2)? |
| B | **No**, two small questions | Are `eval_agent.py` and the demo chain saved too, and under which names (3)? Which caption model builds the missing indexes (4)? |
| C | **No**, one small question once stage 7 and B are done | How are existing project files upgraded (5)? L1 also needs the caption model from B (4) |
| D | **Yes**, after C | none |
| E | **No** | Same as A (1, 2) |

## Verdict: changes-needed

There is one blocking finding, and it is local to §4.6. The design holds, and all three blocking findings of round 1 are resolved. After fixing finding 1 and the four should-fix items, a scoped review of §4.6 plus the changed lines in §4.5 and §4.8 is enough.
