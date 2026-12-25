# Goldfish review of plan 14, round 1

| Field | Value |
|---|---|
| Plan | [14-agent-perception](../completed/14-agent-perception.md) |
| Date | 2026-12-22 |
| Reviewed revision | uncommitted; SHA-1 of the file `1b2fe9bcdbfb0e2a88b6580b6b4c411fbc8dff52` |
| Scope | whole spec, steps A to E |
| Reviewer | a fresh subagent without the design discussion; it read the spec, the AGENTS.md chain, then the source the spec names |
| Verdict | **changes needed**: 3 blocking, 15 should fix, 7 nits |
| Resolution | all 25 findings worked into the spec on 2026-12-22; to be checked in round 2. The evaluation cases were renamed (finding 24): P1, P2, P3, P4, P5 are now L1, L2, R2, T1, B1 |

**Checked again afterwards against code and data:** findings 1, 2 (the 23 ms sliver, 30 fps, the word "we're"), 3, 17 and 23 are correct. The other findings were not checked separately.

The report follows as the reviewer wrote it.

I checked the working tree read-only, with no build and no model runs. I replayed parts of the rules in a scratch script on `data/eval/talk.index.json`. That is the Python index; the C++ word times are documented as at most 120 ms different.

## A. Comprehension

**Problem.** The agent edits almost blind:
- It knows a file's content only once that file is on the timeline.
- It never checks its own result.
- It doesn't notice repeated lines.
- It has no idea what the video is for.

**What gets built**
- **Library search:** two read-only tools and a short per-file summary in the prompt. They answer in source times, because unplaced files have no timeline times.
- **Checking:** plain code compares mistakes before and after the run. The model is only asked to act if the run introduced new ones.
- **Retakes:** a tool that groups similar phrases and gives a cut range for each.
- **Brief:** a per-project text stored outside the document, so it has no undo.
- **Shorter edit results** for large projects.

**Order**

| Step | Content | Why there |
|---|---|---|
| A | Pure functions and their tests | Can't affect the agent |
| B | Baseline evaluation | Needs the C++ agent to still send the web app's text |
| C | Search, summaries, brief, shorter results | First change to what the model reads, so after parity |
| D | Review round | After C |
| E | Retake tool | Only if a real recording shows that Whisper keeps repetitions |

**One run after all steps**
1. The prompt holds the project, assets, file summaries, brief and the main track's footage log.
2. The model searches, edits through operations, and replies.
3. If the run edited something, the app compares issues with the starting document. With no new issues it ends.
4. If calls and at least 30 s are left, the model gets the list once and may fix or defend each point.
5. If that round fails or leaves more issues, the earlier result is returned. Issues still left appear as "Worth checking".

**Excluded:** new analyzers, asking a second model about frames, looking at the edited video, embeddings, choosing models, and most long-video work.

## B. Findings

"Docs" means found from the spec and AGENTS.md files. "Source" means found or confirmed in code or data.

### Blocking

**1. §4.6: pauses inside unpunctuated speech never appear between words.** *(source)*
- Step 1 splits phrases "at pauses of 400 ms or more". In `src/analysis/transcript.cpp`, `words_from_tokens` starts each word at the previous token's end. `shorten_after_pauses` only corrects a word that starts a segment or follows punctuation.
- **Fails:** "So today [1 s pause] so today we're going to look". The second "so" gets the whole pause, the gap is 0 ms, so there is one phrase and no false start. In the talk index, no gap exists except after punctuation.
- **Fix:** also split where a silence from the index overlaps a word or a word boundary. Silences are only stored from 500 ms, so say what happens at 400 to 499 ms. Mention the stretched words in §6.

**2. §4.8: no evaluation case makes the review round run, so "Done when" can pass with step D broken.** *(docs and source)*
- P3 looks like the review's test, but silence cuts land on silence edges, which `cut_in_word` exempts.
- The known end sliver doesn't appear either. The talk is 28 866 ms and its last silence ends at 28 843 ms, leaving 23 ms. `run_once` uses 30 fps, where the shortest clip is 34 ms, so `remove_ranges` swallows it. At 60 fps (17 ms) it would remain.
- For the same reason, P3 can't justify removing DEMO.md's sliver note (§4.11).
- **Fix:** run P3 at 60 fps. Add a case that must trigger a review and keep an explicit request, for example "Delete the first 5 seconds" on `talk`. 5000 ms lies inside "we're" (4760 to 5120), 120 ms from its nearer end. Also assert `reviewed`.

**3. §4.2: the summary rule contradicts its own example.** *(docs; confirmed in source)*
- "A layer that isn't ready reads 'speech: not indexed yet'", but the example shows "no speech" for a clip.
- `analyze.cpp` marks the transcript `skipped` ("no audio") for silent video, and shots `skipped` for audio-only files. `event.mp4` would read "not indexed yet" forever.
- `search_footage` has the same hole: failed or skipped layers are neither in `pending` nor in `note`. Without captions it just says "try other words".
- **Fix:** define wording for pending/running, skipped, failed, ready but empty, and shots ready without captions.

### Should fix

**4. §4.2: the plural rule runs before the stop-word rule, so "this" is never ignored.** *(docs)*
- "this" has 4 characters and becomes "thi", which isn't on the list. The query "this week" becomes {thi, week}, so every unit containing "this" matches at one half.
- **Fix:** remove stop words first, or apply the same rule to the list.

**5. §4.2: a query without words matches everything.** *(docs)*
- "?!" gives 0 tokens, and every unit contains at least half of 0. `find_in_transcript` guards against this with `!query.empty()`.
- **Fix:** return no matches, or `params_invalid`.

**6. §4.7 and P1: "Pass them to add_clip as they are" conflicts with fitting a clip to a length.** *(docs)*
- The square's shot is 8000 to 16000. Passed unchanged, it covers 8 s instead of 3 s. P1 still passes, because it only asks that 0 to 3 s is covered.
- "Overlaps that shot" also accepts source 5001 to 8001, which shows 1 ms of it.
- **Fix:** say "no conversion needed; shorten the range to the length you want". P1 should require an end near 3000 ms and most of the clip inside the shot.

**7. P2 can fail for a correct edit.** *(source)*
- The true sentence is 14 999 to 18 510. The index gives 14 740 to 18 300, so using the tool's times unchanged misses 210 ms.
- **Fix:** allow 250 ms, as `speech_lost` does. Say how close to the end of main counts.

**8. §2.2, §4.3 and §6: the baseline can't deliver what later steps need from it.** *(docs and source)*
- §6 wants step B to show how often each rule fires on good edits. The reports save no final documents, and nothing runs `find_issues` on them. This also makes B depend on A.
- "The baseline runs with `review = false`" refers to an option that doesn't exist until D.
- `desktop_agent.py` rebuilds a fixed `AgentResult`, so `issues` and `reviewed` are lost. The spec only mentions passing the new *request* fields. Case checks also only get `(document, truth)`.
- **Fix:** let `editor-cli` report `issues` before B, save the documents, and list the harness changes.

**9. §4.3: some keys raise false alarms or hide real problems.** *(docs)*
- `no_picture` is keyed by length. Filling the middle of a 10 s gap with a 2 s clip leaves two 4 s gaps, both "new".
- `text_past_video` is keyed by text id. A title 100 ms past the end that ends up 8 s past it after silence cuts isn't reported.
- When the same file is used on two tracks with equal edges, one-to-one matching doesn't say *which* copy is new. The message may name the old clip.
- **Fix:** compare total gap length and overhang, and report them when they grow. Prefer items whose clip id wasn't in `before`.

**10. §4.3 rule 5: "can never lose or worsen an edit" isn't true.** *(docs)*
- Only the number of issues is compared. A model that deletes the flagged clip, or reverts everything, ends with 0 issues and wins.
- **Fix:** weaken the claim, or add a guard such as a limit on how much the length may change.

**11. §4.6: retakes disappear after silences were cut.** *(docs)*
- With pauses gone, "the second trick is | the second trick is to start" across a cut is one phrase. "Cut the silences", then "remove the repeated takes" is a likely order.
- **Fix:** also split where neighbouring clips don't continue the same source.

**12. §4.6: the similarity rule groups unrelated lines.** *(docs, computed)*
- "This is the one." and "This device is on the left side." share 3 of 4 tokens in order, which is 75 %. Transitive grouping then merges more lines.
- **Fix:** limit how far apart the matched tokens may be, or require a shared beginning when lengths differ a lot. Test false groups on the recording too; today only hits are measured.

**13. §4.6: phrases that contain only fillers aren't handled.** *(docs)*
- In "So today." "Um." "So today we…", the retake doesn't "directly follow". Cutting the first take also stops at "Um".
- **Fix:** ignore phrases without tokens when pairing and when finding the next phrase.

**14. §4.6: a take with a pause in it becomes two takes.** *(docs)*
- "The second trick is to start with your best line", then the same line split after "to", gives three takes: the full line and both halves.
- "Keep the last complete take" can't select the two halves together. If the model keeps only the last one, half the line is lost.
- The spec covers only multi-sentence takes.
- **Fix:** join consecutive phrases that match consecutive parts of the same take, or say this isn't handled.

**15. §4.6: cut boundaries have gaps.** *(docs; numbers from source)*
- The boundary can lie after the phrase's own words. For "So," at 1000 to 1150 with silence 1180 to 2500, the boundary is 2500, so cutting the previous take also removes "So,".
- For the last phrase, the range ends at the word time. In the talk that is 27 640, while sound lasts until 27 740, so about 100 ms of speech stays.
- The first phrase has no "phrase before it".
- **Fix:** only use silences that start before the phrase. End the last range at the next silence or the clip's end. Define the first phrase's window.

**16. §4.4: `changes` leaves out tracks.** *(docs and source)*
- With more than 30 items, muting or renaming a track returns `"changed": []`, which looks like nothing happened. `removed_ids` has no overflow count either.
- **Fix:** include changed tracks, or always include the track list, and count hidden removals.

**17. §4.8: removing `agent_runs.json` breaks more than its own test.** *(source)*
- It also holds `revisions`, used by the still valid `Revision` test. The `Agent` test fixture builds its document from `runs[0]`.
- `export_agent_fixtures.py` would also write it again.
- **Fix:** keep `revisions` and one start document in a new file, and update the export script.

**18. §4.8: the fixtures for P1 and P4 aren't defined.** *(docs)*
- Missing: what `clip_1.mp4` shows, P4's lines, pauses and truth format, and that `make_eval_fixtures.py` changes. `run_once` also loads only one file per case.
- **Fix:** specify them and add the scripts to §4.1.

### Nits

19. **§4.1 (docs):** `format_footage_log` lives in `src/agent/`, which `footage` can't use. Say that `asset_footage` returns the data and the agent formats it, and list `footage_log.*` as changed, since the cut-off rule differs.
20. **§4.7 (docs):** "Tool results contain the updated project" and "Footage tools default to Main" stay in the prompt but become partly wrong.
21. **§4.2 (docs):**
    - "Middle" shot is unclear for an even number. In P1 it decides whether the summary already shows the square.
    - Define `on_timeline` for partial overlap.
    - Say what a range past the file's end does.
22. **§4.3 (docs):** say whether `llm_calls`, `looked_at` and `reviewed` include a discarded review round.
23. **§4.10 (source):** `project_file.cpp` already has a `footage` table with one row per file, not per layer. That code is changing right now, so coordinate.
24. **Names (docs):** P1 to P4 are gaps and also evaluation cases with other meanings, for example "if P3 passes" in §4.11. Rename the cases.
25. **§4.6 (docs):** no command runs `find_retakes` on an `analyze` result, which the test needs.

### What is solid

- The problem, the order and the alternatives are clear.
- `map_to_timeline` with a temporary clip works as described.
- Source-based keys for `cut_in_word` survive shifts and ripples. The split exemption is right, and the example message fits the rule.
- Silence and filler cuts from the tools' own ranges raise no `cut_in_word` alarms in my replay.
- P5 tests the brief: the talk has about 20 s of speech, so cutting silences alone isn't enough.
- The existing types and functions the spec builds on (`PerceptionContext`, `EditContext::assets`, `normalize_tokens`, `is_filler`, the prompt constants) exist as described.

## C. Readiness

Judged as if all proposed decisions were approved.

| Step | Ready | Questions I would have to ask |
|---|---|---|
| A | **No** | What does each layer status read as (3)? Where do pauses come from (1)? Also the rules in 4, 5, 9 and 11 to 15 |
| B | **Yes** for plain evaluation runs, **no** for its use in §6 | Which documents are saved, and what runs the rules on them (8)? |
| C | **No** | What do `clip_1` and the P1/P2 tolerances look like (6, 7, 18)? How do track changes appear (16)? What replaces `agent_runs.json` (17)? |
| D | **No** | Which case proves the review works (2)? Where do the numbers for adjusting thresholds come from (8)? |
| E | **No** | Same as 1 and 11 to 15; how is the recording test run (25); what is in the P4 fixture (18)? |

C, D and E also wait for plan 13 stage 7, as intended.

## Proposed decisions awaiting approval

- **14-d:** search by words, without embeddings
- **14-e:** source times named as in `add_clip`
- **14-f:** one review round with fallback (see 10)
- **14-g:** the brief in the project file, outside undo
- **14-h:** retakes only after the recording test
- **14-i:** the desktop's own prompt from step C

These choices aren't in §5 and should be approved too:
- The 80, 20 and 200 ms limits
- The switch at 30 items for shorter results
- The retake thresholds (400 ms, 90 s, 75 %)
- Removing `agent_runs.json`

## Verdict: changes needed

The design holds, and I found no reason to change its direction. The three blocking points are local fixes: where retake pauses come from, a case that exercises the review, and wording for layers that aren't ready. After those and the should-fix items, a fresh review of §4.2, §4.3, §4.6 and §4.8 is enough.
