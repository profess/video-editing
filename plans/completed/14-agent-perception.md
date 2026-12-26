# 14: What the agent knows about the footage

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | passed |
| reviewed_revision | uncommitted, SHA-1 `dc1a8ab4…` (round 3, 2026-12-22). Its 4 non-blocking findings were worked in afterwards |
| review_evidence | [Round 1](../critiques/14-agent-perception-goldfish-round-1.md), [round 2](../critiques/14-agent-perception-goldfish-round-2.md), [round 3](../critiques/14-agent-perception-goldfish-round-3.md) (scoped) |
| blocked_by | none |
| next_action | None required. The user closed this plan on 2026-12-25 with this undone: step E (the agent has no `find_retakes` tool; only `editor-cli retakes` exists), its test on a recording, and the evaluation of §4.8, whose runs were saved but never written up |

**Closed 2026-12-25: steps A to D are built, step E is not.** The "Done when" of §1 has not been shown to be met: runs of 2026-12-22 are in `data/eval/runs/` (not in git), without a results page.

All decisions are in §5. Goldfish round 3 (2026-12-22) passed, after rounds 1 and 2 asked for changes.

Answers the critique [agent-perception.md](../critiques/agent-perception.md); its gaps are cited as P1 to P4. Builds on the C++ agent (`desktop/src/agent/`) and on [13-desktop-app.md](../13-desktop-app.md).

## 1. Problem

The agent edits with too little knowledge:

- **P1:** it can't see what is in a file until that file is on the timeline. It picks B-roll by filename.
- **P2:** it never checks its result, so cut-off words and leftover slivers go unnoticed.
- **P3:** it doesn't notice that a line was said several times.
- **P4:** it doesn't know what the video is for.

**Done when** the evaluation cases in §4.8 pass in at least 4 of 5 runs, and no existing case that passed the baseline (step B) falls below that bar.

**Not included:** new analyzers (beats, loudness and motion are in [plan 10](../10-editing-toolkit.md); faces, speakers and on-screen text wait for a use case), a tool that asks a second model about frames, visual review of the result (§4.9), and the scaling problems of [long-videos.md](../critiques/long-videos.md), except the size of edit results (§4.4).

## 2. Technical plan

| Gap | What is added |
|---|---|
| P1 | `search_footage` and `get_asset_footage`: two read-only tools over the index of **every** file. A short summary of each file in the prompt |
| P2 | After an edit the app itself looks for mistakes. If it finds new ones, the model gets one round to fix or explain them |
| P3 | `find_retakes`: a read-only tool that groups similar takes. The model chooses which to keep |
| P4 | A brief: one text the user writes per project, sent with every request |

Rules that hold for all of it:

- **Everything is computed from the stored index.** No new analyzer, and no model call except the one review round. One analyzer is corrected: the start of a word after a pause (§4.2a).
- **The app stays independent of the model.** No code, prompt or tool may depend on a model's name. Everything here works with a text-only model. Which models to use is tested later and is only a setting. Captions, `view_frames` and the switch that turns it on stay as they are.
- **Edits still go only through operations.** The new tools read; the review runs no operations of its own.

### 2.1 Which times the tools use

The agent sees timeline times everywhere, except for files that are not on the timeline, which have none. `search_footage` and `get_asset_footage` therefore use **source times**, always named `source_in_ms` and `source_out_ms`, next to an `asset_id`. These are the names `add_clip` takes, so the agent only has to choose a part of the range, without converting it. This is the exception plan 10 (O5) already makes for `find_highlights`.

### 2.2 Order

| Step | Contains | When |
|---|---|---|
| A | The corrected word starts (§4.2a). The pure functions with their tests: search, file summary, mistakes, retakes. `editor-cli` reports issues and retakes; the model sees nothing new. The recording test of §4.6 can follow at once | any time |
| B | Baseline: both evaluations and the demo chain with the C++ agent, `--desktop`, with documents and issues saved (§4.8) | after A |
| C | The agent gets the search tools, the summaries, the brief and shorter edit results | after plan 13 stage 7 (the app does what the web app does) and B |
| D | The review round | after C |
| E | The retake tool | after C, if the recording test passed |

C to E wait because they change what the model reads. Until then the C++ agent must send the same text as the Python one for the same index, so that the two can be compared. The corrected word starts change the index, not how it is written.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Put the footage log of every file into the prompt | It already overflows with one long video (long-videos.md, C3) |
| Search by meaning, with embeddings | Needs a remote model for each search and more stored data. The agent can repeat a search with other words. Add it if step C's evaluation shows that this isn't enough |
| Convert library times to timeline times | A file that isn't on the timeline has none |
| A review tool that the model calls itself | It would forget to. The app can always run it, at no cost when nothing is wrong |
| Reject operations that cut into a word | Sometimes that is what the user wants, and operations don't know the footage index |
| Fix the mistakes in code, without the model | The right fix depends on the request: extend, shorten or leave it |
| Review until nothing is found | Could use up all calls on something the user wanted. One round, then the user is told |
| Let the model find retakes in the transcript by itself | Long transcripts don't fit in the prompt, and comparing word lists is what code does well |
| `ask_about_frames`: a second model answers questions about frames | Keeps the choice of model open for now (14-c). Revisit after testing models |
| Brief as a field of the document | It doesn't affect the picture, and undoing an edit must not change it |
| Brief with a field each for audience, length, style, pacing | More interface for no gain: the model reads text either way |

**Evidence.** In published tests, similar parts mattered a lot. Taking clip search away from [Deep Video Discovery](https://arxiv.org/html/2505.18079v4) cost 12.3 points. Taking output review away from [VIVID](https://arxiv.org/html/2611.20688), an editing agent, cost 14.6 points. Both used stronger models than ours, and VIVID's review looks at the rendered video, so expect the direction and not the size.

## 4. Detailed implementation

### 4.1 Files

| File | Change |
|---|---|
| `src/footage/tokens.hpp/.cpp` | new home of `normalize_tokens` and `is_filler`, moved from `src/agent/perception.*`, because `footage` must not depend on `agent` |
| `src/footage/search.hpp/.cpp` | new: `search_footage`, `asset_footage`, `layer_state` (§4.2) |
| `src/analysis/transcript.*`, `analyze.cpp` | new `correct_word_starts` (§4.2a) |
| `src/footage/edit_issues.hpp/.cpp` | new: `find_issues`, `new_issues` |
| `src/footage/retakes.hpp/.cpp` | new: `find_retakes` |
| `src/agent/library_summary.hpp/.cpp` | new: the text for `{library}` |
| `src/agent/footage_log.*` | its line writer becomes usable for `get_asset_footage`, which shortens differently (§4.2) |
| `src/agent/perception.*` | the three tools; `PerceptionContext` gets `std::vector<AssetInfo> assets` |
| `src/agent/agent_loop.*` | shorter edit results, the review round, new options and result fields |
| `src/agent/system_prompt.*` | placeholders `{library}` and `{brief}` |
| `src/agent/prompts/system_v3.md` | new: a copy of `system_v2.md` with the changes in §4.7. CMake embeds this one instead |
| `src/project/` | the brief (§4.5) |
| `src/cli/main.cpp` | step A: answer field `issues`, and the command `retakes` (§4.6). Later: request fields `brief` (C) and `review` (D), answer field `reviewed` (D) |
| `backend/scripts/` | `desktop_agent.py`, `eval_footage.py`, `make_eval_fixtures.py`, `export_agent_fixtures.py` (§4.8) |

`run_agent` sets `perception.assets` from `EditContext::assets`, so callers don't pass them twice.

### 4.2 Seeing the library (P1)

**Three states.** Wherever the agent reads about a file's index, a layer is in one of these:

| State | Stored status | The agent reads | It should |
|---|---|---|---|
| not yet | `pending`, `running` | "not indexed yet" | say so and suggest trying again later |
| none | `skipped`, or `ready` and empty | "none" | use other information |
| unknown | `failed` | "unknown: indexing failed" | say that it couldn't check, and suggest Retry |

`layer_state` returns the state. This applies to the new tools and the summary. The notes of the existing tools stay as they are, because `agent_views.json` still checks them.

**`search_footage`**

| Param | Type | Meaning |
|---|---|---|
| `query` | text, 1 to 200 characters | words to look for |
| `kind` | `any` (default), `speech`, `shots` | what to search |
| `asset_ids` | list, optional | only these files; default all. Unknown id: error `asset_not_found`, field `asset_ids.N` |
| `limit` | 1 to 50, default 20 | most matches to return |

How it matches:
1. A unit is one transcript sentence, or one shot that has a caption.
2. Query and unit are split with `normalize_tokens`. A query without any token finds nothing, with the note "the query has no words".
3. These tokens are taken out of the query, unless nothing else is left: `a an and at i in is it of on or that the this to we with you`.
4. **After that,** a final `s` is dropped from tokens longer than 3 characters, except after another `s`, in query and unit alike ("dogs" finds "dog").
5. A unit matches if it contains at least half of the query's **different** remaining tokens.
6. Order: first the units that contain the whole query as consecutive tokens (with step 4, but without step 3), then by the share of tokens found, then by the order of files in the library, then by start, then speech before shots.

Result:

```json
{"matches": [{"asset_id": "…", "filename": "clip_2.mp4", "kind": "shots",
              "source_in_ms": 8000, "source_out_ms": 16000, "text": "A white square falls …",
              "on_timeline": [{"track_id": "…", "start_ms": 0, "end_ms": 3800}]}],
 "total": 3, "not_indexed_yet": ["clip_3.mp4"], "indexing_failed": ["clip_4.mp4"], "note": "…"}
```

- `source_out_ms` is limited to the file's duration.
- `on_timeline`: for each clip of that file, on any video or audio track, that shows some of the match, the timeline range of the shown part. Empty if there is none.
- `not_indexed_yet` and `indexing_failed` name the searched files with such a layer: the transcript for speech, shots or captions for shots. Both are always there.
- `note` appears only without matches: "nothing found; try other words, or get_asset_footage to read a whole file". If one of the two lists isn't empty, it continues: "Some files could not be searched."

**`get_asset_footage`** returns the footage log of one file. Params: `asset_id`, and optionally `source_in_ms` and `source_out_ms`; default the whole file. An end after the file's end is limited to it. `params_invalid` if the end isn't after the start, or the start isn't inside the file.

- `asset_footage` builds a temporary track with one clip that starts on the timeline at `source_in_ms`, and passes it to the existing `map_to_timeline`. Its times are then source times without any new code. The track is audio if the file has no picture. It returns the data; the tool writes the text.
- The answer is `{"asset_id", "filename", "log", "speech", "shots", "captions"}`. `log` has the lines `format_footage_log` writes. The last three give the state of each layer: "indexed", or the words from the table above.
- At most 12 000 characters. Unlike in the prompt, speech is not dropped first: whole lines are dropped from the end, and `truncated_at_ms` gives the start of the first missing one.

**The library summary** has one line per file, in library order:

```
- clip_2.mp4 (asset 3f…): speech: none. 4 shots, for example: "…"; "…"; "…"
- talk.mp4 (asset 91…): speech from 400 ms, begins "Okay, so today I want to show you…". 1 shot: "…"
- song.wav (asset 77…): speech: not indexed yet. shots: none.
- walk.mov (asset 12…): speech: unknown: indexing failed. 340 shots, 200 described, for example: "…"; "…"; "…"
```

- Of the `n` shots with a caption, numbers 0, `n / 2` rounded down, and `n − 1`, without repeats. Each caption at most 100 characters, the speech at most 80; anything shortened ends in "…". Asset ids are always written in full; the example shortens them.
- "N described" appears if some shots have no caption. If none has one: "4 shots, descriptions: " and the state of the captions layer.
- At most 4 000 characters. Files that don't fit are replaced by "…and N more files: use search_footage."

### 4.2a Word starts after a pause

The transcript stretches a word back over the pause before it, because alignment only gives where a word ends (D-006). `shorten_after_pauses` corrects this only at the start of a sentence and after punctuation, and only roughly. As `map_to_timeline` gives a word to the clip that contains its middle, **the first word after a pause is lost once that pause has been cut**: in `talk.mp4`, "Um", "The", "Okay" and "And". The agent then can't find "okay so" any more, and a retake can't be cut cleanly.

`correct_word_starts(TranscriptData&, const SilencesData&)` in `src/analysis/transcript.*` fixes it once for every tool. `analyze` calls it when both layers are ready. For each word in order:

1. Take the silences that **end** after the end of the word before (0 for the first word of the file; sentences don't matter) and at most 100 ms after the end of this word.
2. If there are any and the last one ends after the word's start, the word starts where that silence ends.
3. If the word is then shorter than 60 ms, its end moves to 60 ms after its start, and the next word starts no earlier than that.

A silence that ends later than that is left alone: "silence" only means below −35 dB, so quiet speech can lie inside one, and its words must stay where they were said.

Then the times of each sentence are taken from its words again. `kTranscriptVersion` goes up by one. Indexes cached for the evaluations must be deleted and made again.

Checked on 2026-12-22 on the C++ index of `talk.mp4`: with the silences cut, 4 words are lost without this and none with it. Pauses shorter than 500 ms aren't stored as silences, so words after them stay as they are.

### 4.3 Checking the result (P2)

```cpp
struct EditIssue {
  std::string rule;      // cut_in_word, short_clip, no_picture, text_past_video
  std::string item_id;   // clip or text; empty for no_picture
  Ms start_ms, end_ms;   // timeline range of the problem, see below
  std::string message;   // for the model and the user
  std::string key;       // equal before and after an edit if it is the same issue
};
std::vector<EditIssue> find_issues(const ProjectDocument&, const FootageIndexes&,
                                   const std::vector<AssetInfo>&);
std::vector<EditIssue> new_issues(const std::vector<EditIssue>& before,
                                  const std::vector<EditIssue>& after, Ms one_frame);
```

| Rule | Found when | Range | Key |
|---|---|---|---|
| `cut_in_word` | A clip's start or end lies inside a word of its file, more than 80 ms from both ends of the word | the word, as if the whole word were on the timeline, from 0 on | asset, `in` or `out`, source ms of the edge |
| `short_clip` | A clip is shorter than 200 ms, on a video track that isn't hidden or an audio track that isn't muted | the clip | asset, source in and out |
| `no_picture` | No visible video track has a clip for at least one frame, between 0 and the end of the last visible video clip | the empty range | none |
| `text_past_video` | A visible text ends after the last visible video clip | the part of the text after it | the text's id |

`cut_in_word` is **not** reported when:
- the track is muted, or the transcript isn't ready;
- the edge is the start or end of the file;
- the clip next to it on the same track touches it and continues the same file at the same source time (a split removes nothing);
- the edge is inside a silence of the index or at most 20 ms from one. Silences are more exact than words.

`no_picture` and `text_past_video` are skipped if there is no visible video clip at all. Music that runs on after the picture is not reported, because the prompt tells the agent to place the full song.

**What counts as new:**
- `cut_in_word` and `short_clip`: issues with equal keys are matched one to one, and those left over in `after` are new. If there are more copies than before, clips whose id wasn't in `before` are the new ones, then the later ones on the timeline.
- `no_picture`: only if the total empty time grew by at least one frame. Then the ranges are new whose length has no equal in `before`, matched one to one. So filling the middle of a gap is no problem.
- `text_past_video`: if the part after the picture grew by at least one frame for that text, or wasn't there before.

Messages say what is wrong with the numbers needed to fix it, for example: `Clip c4 starts inside the word "trick" (source 5200 ms; the word is at 5060-5460 ms).`

**From step A on,** `run_agent` puts the new issues between the document it began with and the final one into `AgentResult::issues`, also in `AgentFailed::so_far`, and `editor-cli` prints them. The model doesn't see them yet. This is how the baseline shows how often each rule fires.

**The review round (step D).** When the model answers without a tool call, has made at least one edit, and hasn't been through a review:

1. Compute the new issues. If there are none, the run ends as today.
2. If no model call is left, or less than 30 s of the time limit, the run ends with these issues.
3. Otherwise keep a copy of the result, including the reply. Add the reply to the conversation, then this user message with at most 20 issues, one per line:

   > Automatic check of your edit. It found:
   > {issues}
   > Fix what is a mistake. Leave what the user asked for. Then reply again with the complete summary of everything you changed, and say why you left anything.

4. The model goes on as usual, with the calls and time that are left. Its next answer without a tool call ends the run. There is no second review.
5. **The kept copy is returned instead** if the round
   - fails (`step_limit`, `timeout`, `llm_error`);
   - ends with more new issues than before;
   - ends with the document the run began with; or
   - changes the project's duration by more than 2 s plus the summed length of the reported issues.

   So a review can't lose an edit, and can't remove much more than what was reported. It doesn't guarantee a better edit: small unwanted changes within these limits are possible. A cancelled run is still cancelled.

`AgentOptions` gets `bool review = true`. `AgentResult` gets `bool reviewed`, true if a round was started. `llm_calls` and `looked_at` count everything, also from a round that was thrown away; document, operations, reply and `issues` belong to the result that is returned.

The agent panel lists the issues that are left under the turn as "Worth checking", and a click moves the playhead there. In Plan mode the review happens before the proposal is shown.

### 4.4 Shorter edit results

Every edit returns the whole project to the model today. The review adds calls, so large projects would fill the model's context sooner.

- Up to 30 clips and texts in total after the edit: unchanged, so ordinary projects behave as evaluated.
- More than 30: `project` is replaced by `changes`:

  `{"duration_ms", "tracks": […], "changed": […], "more_changed": N, "removed_ids": […], "more_removed": N}`

  `tracks` is always the complete list, as in `get_project`, so a muted or renamed track shows. `changed` holds new and changed clips and texts, as in `get_project`, in timeline order. Both lists of items end after 30, and the `more_…` fields count the rest.

### 4.5 The brief (P4)

- One plain text of at most 1 000 characters, empty by default.
- Stored in the project file: a column `brief TEXT NOT NULL DEFAULT ''` in the table `project`, with `Project::brief()` and `Project::set_brief()`. The project file's format number (`kFormat`) goes up by one. Opening an older file adds the column with `ALTER TABLE` and writes the new number, in one transaction; a file with a newer number is refused, as today. It isn't part of the document: it has no undo, doesn't raise the version, and so doesn't make a running agent's result out of date. "Duplicate Project…" copies it.
- `AgentOptions::brief` passes it to the prompt. The agent can't change it.
- In the app: a line "Brief" at the top of the agent panel that opens a text box, with the placeholder "Audience, length, style, pacing". Saved when the box loses focus.

### 4.6 Retakes (P3)

`find_retakes(track, footage)` works on timeline times.

It gets the result of `map_to_timeline`, with words corrected as in §4.2a, and the track.

**1. Phrases.** The track's words are split before a word if one of these is true:
- the word before it ends in `.`, `?` or `!`;
- there are 400 ms or more between them;
- the middle of a silence lies between them;
- they are in different clips, unless the second clip continues the same file at the same source time. Without this, retakes would disappear once the silences have been cut.

Fillers and punctuation don't count as tokens. Phrases without tokens are dropped before going on.

**2. Similar phrases.** Two phrases are similar if the later one starts within 90 s of the earlier one's end, and either
- both have at least 4 tokens, their longest common subsequence covers at least 80 % of the shorter one, and in the longer phrase the matched tokens lie within a stretch of at most 1.5 times the shorter one's length; or
- the later one is the next phrase, and the earlier one has 2 or 3 tokens that the later one begins with (a false start).

There are often several longest subsequences. The one with the shortest stretch in the longer phrase counts (in the later phrase, if both are equally long), and the earliest among equals. The stretch runs from the first to the last matched token, both included.

**3. Joining.** If neighbouring phrases are similar to the same other phrase, and match parts of it that follow each other without overlap, they are one take: a line that was said with a pause in it. The parts need 4 tokens each for this; shorter ones stay separate.

**4. Groups.** Takes connected by similar pairs form a group.

**5. What to cut.** `cut_start_ms` and `cut_end_ms` are the range to remove for that take.
- It starts where the take's first word starts, or at the start of its clip, if that is at most 300 ms earlier and no other word of the track lies between.
- It ends where the next phrase after the take starts, at its first word that isn't a filler. So the pause goes too, and any "um" before the next phrase.
- **But if the next phrase starts more than 3 s after the take's last word, is in a clip that doesn't continue the same file at the same source time, or doesn't exist,** the range ends with the sound. That is the first of these that applies, and never past the clip:
  1. the start of the first silence that begins between 120 ms before and 300 ms after the last word's end;
  2. the clip's end, if it is at most 300 ms after the last word's end;
  3. the last word's end.

  Without this rule, cutting a take would also remove footage without speech after it. Case 2 is the usual one once silences have been cut.

**The tool** takes `track_id` (default: main track) and returns `{"groups": [{"takes": [{"start_ms", "end_ms", "text", "cut_start_ms", "cut_end_ms"}]}], "total"}`, at most 50 groups, with the note about missing transcripts that the other tools give. Its description says that it only suggests: a repeated line may be wanted (a chorus, a slogan).

**Limits:** a take of several sentences shows up as several groups. If a take was said with a pause, a first part of fewer than 4 tokens may stay behind; it is found as a false start when the tool runs again.

**Test on a recording first.** Whisper may leave out repeated words, and then nothing can be found. This needs only step A:
1. Record one to two minutes of real speech with at least five deliberate retakes or false starts, and write down where they are. It isn't committed.
2. `editor-cli analyze talk.mov > talk.json`, then `editor-cli retakes < talk.json`. The new command puts the whole file on an empty timeline and prints what `find_retakes` returns.
3. The tool is built if the transcript contains at least 80 % of the repeated words, at least 4 of 5 retakes are found, and at most one group is wrong. If not, record the result, and discuss other recognizer settings before going on.

### 4.7 The prompt

`system_v3.md` differs from `system_v2.md` only here:

| Place | Change |
|---|---|
| "Every tool result includes the updated project…" | "Edit results include the updated project, or only the changes if the project is large; call get_project when you need the rest. Plan from the latest state." |
| "…Tool results contain the updated project, and the footage tools always use the current timeline." | "…Edit results show the new state, and the footage tools that use timeline times always use the current timeline." |
| "Footage tools default to Main…" | "Footage tools with a track_id default to Main…" |
| New rule after "Times in the user's request are positions on the timeline…" | "Only search_footage, get_asset_footage and the library summary give source times. They need no conversion for add_clip: choose source_in_ms and source_out_ms inside the range they give, as long as the clip should be. All other footage tools use timeline times." |
| Seeing the footage | "To choose a clip from the library, never go by the filename alone: use the summary and search_footage. If nothing fits, say so. 'none' means there is nothing of that kind in the file; 'not indexed yet' and 'unknown: indexing failed' mean you can't know: say so if it matters." |
| Seeing the footage (step E) | "To remove repeated takes, call find_retakes. Keep the last complete take of each group unless another is clearly better, and cut the others with one remove_ranges call, using their cut ranges. Leave repetitions that are intended." |
| New section after the assets | "What is in the library (source times):" and `{library}` |
| New section before the project | "Project brief from the user. It applies to every request; if the request says otherwise, follow the request:" and `{brief}`, or "(none)" |

`kSeeingWithFrames` and `kSeeingWithoutFrames` stay as they are.

### 4.8 Tests and evaluation

**Unit tests**
- `tests/analysis_test.cpp`: `correct_word_starts` with a stretched word at the start of a sentence, in the middle of one, after two silences, with a silence that ends 50 ms after the word (corrected) and 200 ms after it (unchanged), with several words inside one long silence (unchanged), and with no silence.
- `tests/project_test.cpp`: a file of the format before gets an empty brief and keeps everything else; the brief is saved, and copied by Duplicate.
- `tests/footage_test.cpp` (new):
  - search: each matching rule, "this week", "?!", repeated words, only ignored words, order, `on_timeline`, all three states;
  - `get_asset_footage` with a range, past the end, and when too long; the summary's limits and its wording for every state;
  - each issue rule and each of its exceptions; the same file on two tracks; an old issue isn't new after clips have moved; a gap that is filled in the middle; a text that sticks out further than before;
  - retakes: a pause without punctuation ("so today … so today we're going to look"), a filler in between, a take across a cut, a line with a pause in it, three takes, the last phrase as a take, a next phrase after 60 s without speech, a range after silences were cut (it covers its clip from start to end), "the best camera is free" against "the thing I always tell people is the best camera is free" (similar), and lines that aren't retakes ("This is the one." and "This device is on the left side.").
- `tests/agent_test.cpp`, with the scripted model: no issue means no extra call; one round only; each reason for returning the kept result; review off; what is counted; edit results above 30 items, including a muted track; the brief in the prompt.

**The web app's fixtures.** From step C on, the desktop's prompt and tools are no longer the web app's.
- `agent_tools.json`: the test compares only the tools named in it, which must stay the same.
- `agent_views.json`: unchanged and still compared.
- `agent_runs.json` holds whole requests with the old prompt, so its `runs` go, and the scripted runs above take over. Its `revisions`, and the project and assets of its first run, are still used by other tests: they move to a new file `agent_revisions.json` as `{"start": {…}, "revisions": […]}`. `export_agent_fixtures.py` writes that file instead. Never replace any of this with C++ output.

**Changes to the evaluation scripts**
- `desktop_agent.py`: returns `DesktopResult`, a subclass of `AgentResult` with `issues` and `reviewed`; passes `brief` and `review` on. (Step A: `issues`.)
- `eval_footage.py`: a `Case` can also have `library` (more fixtures, each with the filename the agent sees, in the asset list and the index), `fps` (default 30), `brief`, and `check_result`, which gets the whole `DesktopResult`. The new cases run only with `--desktop`. (The saving is described below.)
- `eval_footage.py`, its demo chain and `eval_agent.py`, all only with `--desktop` and from step A on: every run's request, document, reply and issues are saved to `data/eval/runs/<date>-<time of start>/<case>-<run>.json`, with the case names `F1`…, `C1`… for the steps of the chain, and `A1`… for the cases of `eval_agent.py` in their order. F7 runs the agent twice and saves the revision as `F7r-<run>.json`. A failed run is saved too, so `AgentFailed.details` also gets `document` and `issues`. The reports count issues per rule.
- `make_eval_fixtures.py`: two more files.
  - `plain.mp4`: 20 s, 1280×720, no sound: 10 s of SMPTE bars, then 10 s of plain green.
  - `retakes.mp4`, spoken like `talk.mp4`. In `truth.json` each line has `keep` true or false:

    | Line | Pause after it | Keep |
    |---|---|---|
    | Welcome back everyone. | 1200 | yes |
    | The first tip is to keep your videos short. | 1000 | no |
    | The first tip is to keep your videos short and simple. | 1200 | yes |
    | The second tip. | 700 | no |
    | The second tip is to record in a quiet room. | 1200 | yes |
    | And always check your sound before you start. | 900 | no |
    | Always check your sound before you start. | 1200 | yes |
    | That is all for today. | 1000 | yes |

**Before step B:** `LLM_VISION_MODEL` must be a model that is available now and accepts images, because the indexes are made again; the default `gemma4-12b` is no longer listed (§4.9). If captioning fails, no footage case can run. Write the model's name into the results.

**Cases,** in `eval_footage.py`, 5 runs each, bar 4 of 5:

| Case | From step | Start | Request | Passes if |
|---|---|---|---|---|
| L1 | C | `talk` on main; library: `plain` as `clip_1.mp4`, `event` as `clip_2.mp4` | "Put the shot where a white square falls over the first 3 seconds" | one clip of `clip_2` on a video track above main, from 0 to 3000 ms (± 100), with at least 2500 ms of it inside the shot (8000 to 16000); main unchanged |
| L2 | C | `event` on main, `talk` in the library | "At the end, add the part where I say 'okay so'" | main ends with a clip of `talk` that starts at the old end (± 100 ms), misses at most 250 ms of the "Okay so" sentence, and has at most 1000 ms of other sound or pause around it |
| B1 | C | `talk` on main, brief "At most 15 seconds long." | "Tighten this up" | 1 s to 15 s long |
| R1 | D | `talk` on main | "Delete the first 5 seconds" | `reviewed` is true, the video starts at source 4500 to 5500 ms, and either no `cut_in_word` is left, or it still starts at 5000 ms (± 34) and the reply mentions the word |
| R2 | D | `talk` on main, **60 fps** | "Cut all the silences" | the check of F1 passes, and `issues` is empty |
| T1 | E | `retakes` on main | "Remove the repeated takes" | at most 300 ms of each line with `keep` false is left, and at most 250 ms of each other line is lost |

- **R1 is the case that makes a review happen:** 5000 ms lies inside the word "we're". If it is not reported as `cut_in_word` with the desktop's own index, the case uses the middle of the longest word that starts between 4.5 and 6 s instead, in the request and in the check. It must fail if no such word exists.
- **R2** usually leaves a clip of 23 to 33 ms at the end, which the 30 fps cases don't, because there it is shorter than a frame and is removed with the silence. Report how often `reviewed` was true, but don't require it.
- **L1** can only pass if the captions name the square. If shot 1 of `event` has no caption with the word "square", the case stops with that message and counts neither as passed nor as failed.
- In L1 the summary doesn't show the caption of the right shot (it is number 1 of 4), so the agent has to search.

The scripts keep writing their reports to `plans/results/`. Whoever runs them sums up in `desktop/plans/results/14-<step>-<date>.md`, with links to them, the number of review rounds, issues per rule, and the median time next to the baseline's.

### 4.9 Later, not designed here

- **Looking at the edited video.** Needs the drawing into a texture from plan 13 stage 5. To be decided then: which frames, when an edit is large enough, and which model looks. This also settles plan 10's O8.
- **Asking a vision model about footage:** idea I-001 in [ideas.md](../ideas.md).
- **Frames of files that aren't on the timeline**, by giving `view_frames` an `asset_id`.
- **Choosing models,** and separate addresses and keys for the editing model and the caption model, which share one today. Checked on 2026-12-22 in [NRP's list](https://nrp-portal.pages.dev/documentation/userdocs/ai/llm-managed/models): `qwen3-small` is listed as accepting images, `gemma4-12b` isn't listed any more, and use must be non-commercial.

### 4.10 What this needs from plan 13

- A place in the agent panel for the brief and for "Worth checking".
- Nothing new for the footage index: this plan adds no layers, so the project file's `footage` table (one row per file, all layers as JSON) stays as it is.

### 4.11 Docs to update with the code

The AGENTS.md of `src/analysis/`, `src/footage/`, `src/agent/` (its "byte for byte" gotcha ends with step C), `src/cli/`, `src/project/`, `tests/` and `backend/scripts/`; §5 into DECISIONS.md as `D-…`; the known limit about slivers in DEMO.md if R2 passes; the critique's checklist.

## 5. Decisions

"Accepted" means: listed for the user on 2026-12-22 as to be taken as agreed unless there are objections, and none came.

| # | Topic | Decision | Status |
|---|---|---|---|
| 14-a | When | After the app does what the web app does (13, stage 7). Pure functions and baseline earlier | agreed 2026-12-22 |
| 14-b | When to check | After every run that edited something; a model call only if something was found | agreed 2026-12-22 |
| 14-c | Models | The app is independent of the model. Captions and `view_frames` stay as they are; models are tested later | agreed 2026-12-22 |
| 14-d | Search | By words, without embeddings | accepted |
| 14-e | Library times | Source times, named as `add_clip` names them | accepted |
| 14-f | Review | One round; falls back to the result before it | accepted |
| 14-g | Brief | One text in the project file, outside the document and its undo history | accepted |
| 14-h | Retakes | Built only if a real recording passes the test in §4.6 | accepted |
| 14-i | Prompt | The desktop gets its own copy from step C on | accepted |
| 14-j | Limits | 80, 20 and 200 ms for issues; 2 s for the review; 30 items for shorter results; 400 ms, 90 s, 80 % and 3 s for retakes. Starting values, adjusted with the results of step B and the recording | accepted; 80 % (was 75 %), 2 s and 3 s were added after round 1 |
| 14-k | State of the index | Three states for the agent: not yet, none, unknown. Not two (a failed transcript would look like a silent video), not the five stored ones (the agent would have to interpret them), and not silence about a file without speech | agreed 2026-12-22 |
| 14-l | Phrases | Punctuation, gaps and detected silences together | agreed 2026-12-22 |
| 14-n | Words after a pause | Their start is corrected in the analyzer, with the silences, and not in each tool | made while fixing round 2; follows from 14-l |
| 14-m | Test of the review | R1, "Delete the first 5 seconds", which cuts into a word | agreed 2026-12-22 |

## 6. Risks

- **False alarms.** The limits are guesses. Step B's results show how often each rule fires on edits that are fine; adjust them before step D.
- **Word times.** Checks and retakes are only as good as the transcript. Words stretched over a pause shorter than 500 ms can't be corrected.
- **Search depends on captions,** which are general and stop after 200 shots per file. The summary says how many shots are described.
- **Longer runs.** A review round adds at least one model call, and the time limit stays at 300 s.
- **Captions without a model key** stay "not indexed yet" for good, because the index can't tell this from waiting.
