# 20: Faster montages (slow answers, many zooms at once, sections, the drop)

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | not-run |
| reviewed_revision | none |
| review_evidence | none |
| blocked_by | Steps c and d have to be reworked (§6) |
| next_action | Step a is built. Rework steps c and d, then a goldfish review |

| Step | Content | Status | Depends on |
|---|---|---|---|
| a | Slow answers are kept | completed (2027-01-01, D-045; [as built](#as-built)) | nothing |
| b | `set_keyframes` for many clips | draft | nothing |
| c | The drop | draft | nothing |
| d | `plan_cuts`: sections on beats | draft | c |

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/model`, `src/agent`, `src/operations` and `src/footage`. All paths are from the repo root.

## 1. Problem

On 2026-12-29 the user asked the agent for a 30-second montage of a Minecraft clip, cut to a phonk song, with 4 long clips, a drop at 8 s and 16 short clips. It ran for minutes, timed out, and everything was lost. Failed runs leave no trace, so the cause of that run is inferred. These facts are measured:

| Fact | Evidence |
|---|---|
| An answer that takes over 90 s is thrown away and asked for again, up to three times. Against a server that never answers, a run fails after 272 s without having done anything | `ChatEndpoint::timeout` and `is_temporary` in `src/model/chat_client.*` |
| Zooming 16 clips takes 16 calls of `set_keyframes`. A run has at most 16 model calls. Each result repeats the whole project | `src/operations/edits/set_keyframes.cpp`, `ToolRunner::accept` |
| `get_beats` only makes parts of equal length, and can't put the drop at a wanted time | `divided` in `src/agent/tools/music_tools.cpp` |
| The drop of the user's song is given as 3.06 s, which is wrong: the file starts with 0.2 s of silence, and the beat's "3 s before" include it. Without that, the strongest rise is 2.1 LU at 46.2 s, below the limit of 3 LU | calculated from the stored index |

**Done when** steps a to d are built with their tests, and no evaluation case that passed before falls below 4 of 5 (§4.5).

**Not included:** streaming answers, keeping the work of a run that timed out, provider settings such as "thinking off" (no code may depend on a model), new evaluation cases, comparing models, and another default model (the user left these out on 2026-12-29).

## 2. Technical plan

1. **Time belongs to the run, not to one answer.** The agent waits for an answer as long as the run has time.
2. **What repeats goes into one call.** `set_keyframes` takes many clips, with times counted from each clip's start.
3. **The app calculates, the model chooses** (D-034). A new tool `plan_cuts` turns "4 clips to 0:08, then 16 to 0:30, drop at 0:08" into the range of the song and the place of every clip. The model only picks the moments.
4. **A doubtful drop is called doubtful.** The user can also say where it is.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Stream answers, and end them only when nothing comes for a while | Better in the long run (it would also show progress), but a new parser and new failure modes. Step a solves the loss with a few lines. |
| Only raise 90 s to a higher number | A slow answer would still be thrown away, later. |
| A second operation for many clips | Two ways to do the same; the model has to choose. |
| `sections` as one more parameter of `get_beats` | `get_beats` reads the timeline, so the song would have to be placed, asked about, trimmed and asked about again. `plan_cuts` reads the library and needs one call. |
| One tool that builds the whole montage | It would choose the moments by score alone. "Fights and explosions" needs the captions, which the model reads. |
| Find the drop by the bass instead of the loudness | Would need a new index layer and songs with known drops to test it. When the rule here fails on more songs. |

## 4. Detailed implementation

### 4.1 Step a: slow answers are kept

`src/model/chat_client.*`:

- `ChatEndpoint::timeout` becomes `std::optional<std::chrono::milliseconds>`, absent by default: an attempt may then take until the deadline. New: `connect_timeout{10'000}`, set as `CURLOPT_CONNECTTIMEOUT_MS`.
- `Reply` gets `bool timed_out`. It is true if curl returns `CURLE_OPERATION_TIMEDOUT` and the connection had been made (`CURLINFO_PRETRANSFER_TIME_T` > 0). `is_temporary` is false for it, so it isn't repeated. A connection that fails or takes over 10 s is retried as before, and so are 408, 409, 429 and 5xx.
- With `Deadline::max()` and no `timeout`, set no curl limit (0). Today's `duration_cast` of that difference must not overflow.

**Captions keep 90 s:** they pass `Deadline::max()`, so without a limit one lost answer would stop a worker for good. Their clients (`src/app/settings/model_settings.cpp`, where the function is told which client it makes, and `run_analyze_command` in `src/cli/main.cpp`) set `timeout` to 90 s. A caption that times out counts as failed at once, as `caption_shots` already handles.

**The run keeps its 5 minutes** (decided by the user, 2026-12-29).

**Tests** (`tests/chat_client_test.cpp`): an answer that comes after a delay longer than a former attempt is returned, and the server saw one request; an attempt over an explicit `timeout` fails after one request; the existing tests for retries, the deadline and stopping stay as they are.

<a id="as-built"></a>**As built,** simpler than above: `ChatEndpoint::timeout` is gone, and `caption_shots` gives each request a deadline of 90 s. So neither `timed_out` nor a setting per client is needed: an answer that takes too long has no time left to be asked for again. Afterwards `eval_agent` ran [once](results/20-agent-eval-2027-01-01.md): case 9 passes 2 of 5 instead of 0, because some answers take over 180 s; 11 and 12 (B-roll, music) are below the bar too, and no cause of that was looked for.

### 4.2 Step b: `set_keyframes` for many clips

`src/operations/edits/set_keyframes.cpp`. The operation isn't on `main` yet, so its parameters may change. The history keeps documents and never replays old operations, so projects made meanwhile still open.

| Parameter | Was | Now |
|---|---|---|
| `item_ids` | `item_id` | 1 to 200 clips or texts, all with the same animation |
| `keyframes[].at` | `at_ms` | a number, read as `times` says |
| `times` | (none) | `timeline_ms` (default), `ms_from_start`, `percent_of_length` (0 to 100) |

- For each item, `at` becomes a timeline time first: `at`, `start + at`, or `start + round(length · at / 100)`. After that everything is as today.
- All or nothing. An error names the item in its message and the parameter in `field`: `item_not_found` at `item_ids.<i>`, `keyframe_outside_item` at `keyframes.<i>.at` with the item's length, `property_not_applicable`, `track_locked`. An id given twice counts once, as in `find_clips`.
- `nothing_to_change` only if none of the items would change.
- `describe_operation`: "Animated the size of 16 clips".
- **Window:** `setKeyframe` and `removeAnimation` in `src/app/editor/editor_session.cpp` send `item_ids` with one id.
- **Prompt:** "Zoom punch on several clips: one call with all their ids, times ms_from_start, scale_percent 125 at 0 and 100 at 250. Slow zoom over whole clips: times percent_of_length, 100 at 0 and 115 at 100." The line about every impact stays, with the new names.

**Tests:** the entries of `tests/cases/operations/keyframes.json` get the new names, their expected values don't change. New cases: two clips of different lengths with `ms_from_start` and with `percent_of_length`; a clip with a speed; one clip too short (nothing changes); an unknown second id; removing from two clips of which one is animated.

### 4.3 Step c: the drop

`src/footage/music.*`; `biggest_rises` moves here from `music_tools.cpp`, because step d needs it too.

- **Silence at the start isn't a rise.** The sound starts at the first window that is at least `median − 200` (20 LU under the median of all windows above −700). `rise_at` gives nothing if any of the 30 windows before the beat lies before that. Don't use `whole_db10`: indexes made before 2026-12-29 can hold −700 there.
- **A weak rise is named as such.** Each rise gets `clear`: true from 3 LU on. If none is clear, the best one is given alone with `clear: false`, if it has at least 1.5 LU. Otherwise the list is empty, as today.
- **Tool description and prompt:** if `clear` is false, say in the reply that the drop is a guess, and at what time of the song.

**Checked by calculation on the user's song:** 3.06 s is gone, and 46.2 s is left with 2.1 LU, `clear: false`. Whether that is the drop has to be heard.

**Tests** (`tests/footage_test.cpp`): 0.5 s of silence, then an even song: no rise; the same with 10 LU more at 30 s: only that one, clear; with 2 LU more: that one, not clear; with 1 LU: none. A pause of 2 s in the middle before a louder part still counts as a rise.

### 4.4 Step d: `plan_cuts`

New: `src/agent/tools/cut_plan.cpp` (the tool) and, in `src/footage/music.*`, the pure part. `get_beats` loses `parts`; its beats, rises and `starts_there` stay.

**`plan_cuts(song_asset_id, sections, drop_at_ms?, drop_in_song_ms?)`**

- `sections`: 1 to 20 of `{end_ms, clips}`, in order. The first starts at 0, each other one where the one before ends. "45 s in 9 clips" is one section.
- `drop_at_ms`: when the drop should come in the video. `drop_in_song_ms`: where it is in the song, if the user said so; else the first of the rises.

**Calculation,** with the song's beats in source ms:

1. `drop` is the beat nearest to `drop_in_song_ms`, or the best rise. `song_in = drop − drop_at_ms`; without `drop_at_ms` it is 0. Beats then lie at `beat − song_in` in the video.
2. The end of each section but the last moves to the nearest beat. If a section ends at `drop_at_ms`, that is exactly the drop.
3. A section from `S` to `E` with `n` clips has the `m` beats strictly between them. Cut `i` of `1 … n − 1` is the beat nearest to `S + (E − S) · i / n`, its index limited to `[index of cut i − 1, plus 1; m − n + i]` (indexes from 0, the one before the first cut is −1). So no cut is lost and all differ.

**Answer:** `song` (`asset_id`, `source_in_ms`, `source_out_ms`, `timeline_start_ms` 0: what `add_clip` takes, or `trim_clip` if the song is on the timeline already), `clips` (`start_ms`, `end_ms`, `length_ms`), `longest_ms`, `bpm`, and `drop` (`at_ms`, `in_song_ms`, `clear`) or null.

**Errors:**

| Rule | When | Message says |
|---|---|---|
| `asset_not_found`, `no_beats` | no such file; not indexed yet, not a music file, or failed | the reason, in the words of `get_beats` |
| `sections_not_increasing` | an `end_ms` not above the one before | field `sections.<i>.end_ms` |
| `too_many_clips` | `m < n − 1` | the most clips that fit; field `sections.<i>.clips` |
| `no_drop_found` | `drop_at_ms` is given and there is no rise | to ask without it, or with `drop_in_song_ms` |
| `drop_too_early` | `song_in < 0` | where the drop is, which is the latest it can come |
| `song_too_short` | the song ends before the last section | how much of it is left |

**`find_highlights`:** with `length_ms`, a moment whose range overlaps that of a better one of the same file is left out, before `limit` counts. The answer gets `total`, how many there are without `limit`. So the model learns at once that a 30 s clip has no 20 separate moments.

**Prompt,** "Editing to music", replaces the steps 1 to 6:

1. `plan_cuts` with the sections the user wants. Without sections: one, with a clip about every 2 to 5 s.
2. `find_highlights` with `length_ms` = `longest_ms` and `limit` = the number of clips. If `total` is smaller, call `plan_cuts` again with that many clips and say so in the reply. Never show a moment twice unless the user wants it.
3. The song on a new audio track with `sync_lock=false`, with the range of `song`.
4. One `place_clips`: clip `i` starts at `start_ms`, `source_in_ms` is that of its moment, `source_out_ms` is `source_in_ms + length_ms`. The best moment goes to the clip that starts at the drop.

**Tests:** `footage_test.cpp` for the calculation (by hand: beats every 500 ms; sections 8 s with 4 and 20 s with 8; a section with as many clips as beats allow, and one more; a section end between two beats). `agent_test.cpp` for the tool, each error, `drop_in_song_ms`, overlapping highlights and `total`. The tests that count the tools need the new number.

### 4.5 Checks at the end

- **The existing evaluations, once** (`eval_agent` and `eval_footage`, 5 runs, `gemma4-12b`), because tools and prompt changed. The bar for H1 to H7 stays 4 of 5: H1 now uses `plan_cuts`.
- **By hand:** the user tries their montage request again in the app.

**With every step** (root AGENTS.md, step 5): the AGENTS.md of the folders touched, this plan's tracking, the [index](README.md), and the results in `plans/results/20-faster-montages.md`. In `DECISIONS.md`: P1 with step a, P2, and P3 with P4. Correct plan 10 §4.2 (`parts`) and §4.4 (`set_keyframes`) with a link to here.

## 5. Decisions

**Proposals, not confirmed by the user:**

| # | Proposal | Instead of |
|---|---|---|
| P1 | A slow answer may use all the time the run has left. **A run keeps its 5 minutes:** the user rejected 10 on 2026-12-29, it has to get faster instead | 90 s per answer |
| P2 | `set_keyframes` itself takes many clips, with times from each clip's start or in percent of its length | an operation of its own |
| P3 | A new tool `plan_cuts` replaces `parts` of `get_beats` | one more parameter |
| P4 | If the song has no clear drop, the app offers its best guess and the agent says that it is one | saying nothing, or guessing silently |

## 6. To rework before the goldfish review

What the user said on 2026-12-29, after the text above was written:

1. **It must get faster, not get more time.** Most of the time goes into what the model writes, and step d still lets it write out every clip. To design: one tool that places the song and all clips itself and records ordinary operations, as `cut_silences` does (D-023). The model gives the sections, and moments only if the user asked for a certain kind. This would replace `plan_cuts` in §4.4 and the alternative in §3 that rejects it.
2. **The drop of the user's song is at about 0:26.** Step c misses it, because the loudness hardly changes there. The strength of the beats does: it rises from about 30 to 75. The mean of 16 beats after minus 16 before is highest at 24.4 s, calculated from the stored index. So §4.3 should compare the strength of the beats, not only the loudness.
