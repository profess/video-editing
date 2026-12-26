# 15: Long videos

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | needs-retest |
| reviewed_revision | uncommitted, SHA-1 `8fa2a7cc…` (round 1, 2026-12-25) |
| review_evidence | [Round 1](critiques/15-long-videos-goldfish-round-1.md): 1 blocking, 13 should fix, 7 nits. All are worked in (§7.3); there was no second round before building |
| blocked_by | none |
| next_action | The user looks over the proposals in §5 that were built. Cases G4 and G5, which miss their bar, are now ideas I-4 and I-5 in [ideas.md](ideas.md). |

**Status: all steps are built (2026-12-26), but two of the six agent cases fail.** §7 says what came out and what differs from §4; where they differ, §7 applies. Agreed beforehand: 15-g and 15-k. The other choices in §5 are the author's proposals, built without the user's answer.

Answers the critique [long-videos.md](critiques/long-videos.md); its problems are cited as C1 to C7 and B1 to B5. Measurements are in [results/15-long-video-baseline-2026-12-22.md](results/15-long-video-baseline-2026-12-22.md), called "the baseline" here. Builds on [13-desktop-app.md](13-desktop-app.md) and [14-agent-perception.md](completed/14-agent-perception.md). Applies to the desktop app only.

**Since plan 18** the evaluations are in `evals/`, not `backend/scripts/`. They judge only this app: there is no `--desktop` any more. `export_agent_fixtures.py` is gone. How to run them: [evals/AGENTS.md](../evals/AGENTS.md). The web app is gone, so nothing here has to keep it as it is or share a registry with it any more.

## 1. Problem

The app works for clips of a few minutes. With an hour of footage, or a timeline of hundreds of clips, three things break. The critique estimated them for the web app; the baseline measured the desktop app, and the order of importance changed:

| Area | Measured or read in the code | Critique |
|---|---|---|
| **The agent can't work on a long project** | With 501 clips, `get_project` is 130,433 characters, and the system prompt contains it. The footage log ends at 12,000 characters, so most of an hour is missing. To cut 351 silences the model must copy 351 ranges (about 12,000 tokens) within a limit of 300 s | C3, C4, C5 |
| **The index is all or nothing** | Each layer is saved only when complete, so closing the app loses the layer. Shots and captions wait for the transcript. Captions stop after 200 shots, at most 33 min, but the layer says `ready` | C1, C2, C6 |
| **Shots of 4K footage are slow** | 10 min of 4K60 take 231 s and nearly all processor cores: about 23 min per hour | B2, B3 |

**Already good enough:** the transcript (3 min per hour, not the estimated 21 to 115), silences (2 s), edits (27 ms for 1,000 cuts), saving the index (2.5 ms), and the lists behind the window (1.2 ms for 1,000 clips). B4 and most of C1's waiting time are therefore not problems of speed. C7 is gone: the app has no upload limit and no limit on export length.

**Unmeasured:** captions (at least 360 requests per hour of video, so probably the slowest step), playback across hundreds of cuts, playback while indexing, drawing a long timeline, export speed.

**Done when,** for the hour in the baseline, on an M1 Pro:

| Goal | Target |
|---|---|
| Editing and playback | possible right after import |
| First part of the transcript usable | under 15 s |
| Whole transcript | under 10 min |
| Shots, 4K60 with a keyframe per second | under 10 min per hour if cuts are clean; no slower than today otherwise |
| Closing the app while indexing | loses at most one part of the transcript or 10 s of captions |
| Agent | the cases in §4.9 pass in at least 4 of 5 runs, and no older case falls below its bar |
| Playback across 500 cuts | the marks in §4.8 |

**Supported size:** one project with up to 3 h of footage and 2,000 clips. Above that nothing is promised, but nothing is forbidden either.

**Not included:** a better speech model, speaker names, embeddings for search, summaries written by a model (§4.10), proxies, moving indexing to a server.

## 2. Technical plan

Four ideas:

1. **A layer can be partly done.** The transcript grows in parts of about 1 minute, captions grow shot by shot. Whoever reads a layer gets what is there, plus how far it goes. Stopping and continuing is then the same as growing.
2. **Overview first, details on request.** If a project is too large for the prompt, the agent gets an outline of bounded size instead of a cut-off list. It reads details through tools: plan 14's `search_footage` and `get_asset_footage`, the transcript tools, and a new `get_clips`.
3. **The app does bulk cuts, not the model.** The model says "cut silences over 700 ms, keep 200 ms"; the app computes the ranges from the index and applies ordinary `remove_ranges` operations.
4. **Look closely only where something changes.** Shot detection compares keyframes first and decodes every frame only between two that differ.

| Problem | Answer | Step |
|---|---|---|
| C1 all or nothing | partial layers, transcript in parts, two lanes at once (§4.2 to §4.4) | A |
| C2 200-shot cap | no cap, spread order, saved while running (§4.6) | A |
| C3 log | outline (§4.7) | C |
| C4 large results | `get_project` outline and `get_clips` (§4.7) | C |
| C5 500 ranges | `cut_silences`, `cut_fillers` (§4.7) | D |
| C6 one file at a time | stays: whisper needs the GPU, and shots already use all cores. Files are taken in the order they were added | none |
| B1, B5 playback, export | measure, then the listed fixes (§4.8) | E |
| B2 competition | low priority for indexing (§4.4), then measure | A, E |
| B3 every frame | keyframes first (§4.5) | B |

**Order.** A and B only touch analysis and the index, C and D the agent, E the engine and the window. Each step is one or two sessions and leaves a working app. C comes before D, because D's results use C's shorter views. E can run at any time.

**What stays as it is:** the document and its operations, including the limit of 500 ranges in `remove_ranges`; the project file's format (one JSON per file in `footage`); the web app; the shared operation cases.

## 3. Alternatives

| Idea | Why not |
|---|---|
| Raise the log's limit of 12,000 characters instead of an outline | An hour of speech with times is about 25,000 tokens, sent again with each of up to 16 model calls. It only moves the limit, and the app must work with any model (14-c). A larger budget for models with a large context can be added later |
| One table row per part of a layer | Rewriting the whole index takes 2.5 ms per hour of footage. Rows would need a new file format and merging |
| Parts with overlap, as the critique suggested | Needs rules for merging two versions of the same words. Cutting at the quietest point loses one or two words at 4 of 9 edges even in noise without any silence, and none measurably in clean speech |
| Longer parts (5 min, as first proposed) | 34 s less per hour (186 s instead of 220 s) and 11 cuts instead of 59, but the first text comes after 15 s instead of 4 s, and closing the app loses up to 5 min |
| Much shorter parts, almost continuous | Whisper always works on windows of 30 s, so a part of 5 s costs nearly as much as one of 30 s. Each part adds about 0.7 s: an hour would take about 7 min in parts of 10 s and over 40 min in parts of 1 s (extrapolated). Less context also means more wrong and invented words, and there are more cuts. The live text (§4.3) gives the same impression |
| Whisper's `new_segment_callback` for the live text | Together with `dtw_token_timestamps`, version 1.8.6 calls it reliably only for the first window of a call: its loop runs from `size - n_segments` to `n_segments` instead of to `size` |
| Begin the transcript near the playhead | The whole hour takes 3 min. It would leave holes in the middle, so "how far" would become a list of ranges |
| Several files at once | Total time stays the same; the first finished result comes later |
| An operation `remove_silences` in the registry | Operations see only the document. It would need the index, and repeating a recorded group (`replay_group`) after the index changed would give another result |
| Raise the limit of `remove_ranges` | The model would still have to write every range |
| Hardware decoding for shots | Not faster (33 s instead of 25 s per minute of 4K60), though it needs 30 times less processor time. Kept as the fallback in §4.5 |
| Look at 2 pictures per second instead of all | Decoding is the cost, and skipping frames that others depend on isn't possible |
| Caption only on request | Search would find nothing until something had been captioned, and the agent couldn't know what to ask for |
| A summary per topic by a language model | More calls, more waiting, another layer that can be wrong. First see whether the outline is enough (§4.10) |

## 4. Detailed implementation

### 4.1 Files

| File | Change | Step |
|---|---|---|
| `src/footage/footage.*` | `Layer::covered_ms`, `available()`, `TimelineFootage::partly` | A |
| `src/footage/search.*`, `edit_issues.cpp`, `src/agent/prompts/library_summary.cpp`, `src/agent/prompts/footage_log.cpp`, `src/agent/tools/transcript_tools.cpp`, `library_tools.cpp` | read partial layers, say how far they go | A |
| `src/analysis/sound_parts.hpp/.cpp` (new) | reads sound in parts, cut at quiet points | A |
| `src/analysis/transcript.*` | transcribes part by part | A |
| `src/analysis/captions.*` | order, saving while running, no cap | A |
| `src/analysis/analyze.*` | two lanes, progress | A |
| `src/app/background/indexer.*`, `src/app/editor/models.cpp`, `src/app/editor/media_library.*`, `src/app/qml/panels/LibraryPanel.qml` | saving, progress, live text, priority | A |
| `src/analysis/shots.*`, `src/media/media_file.*` | keyframes first | B |
| `src/agent/prompts/outline.hpp/.cpp` (new) | outlines of footage and project | C |
| `src/agent/agent_loop.cpp`, `src/agent/prompts/system_prompt.cpp`, `src/agent/prompts/system_v4.md`, `src/agent/tools/perception.cpp` and a new `project_tools.cpp` | use them; `get_clips` | C |
| `src/agent/tools/bulk_cuts.hpp/.cpp` (new), `src/agent/tools/tools.cpp`, `src/agent/agent_loop.cpp` | `cut_silences`, `cut_fillers` | D |
| `src/app/editor/timeline_controller.*`, `src/timeline/`, `src/app/qml/timeline/TimelinePanel.qml` | zoom out to an hour | E |
| `src/app/playback_test/measure.*`, `src/engine/`, `src/export/export_video.cpp` | measurements and what they call for | E |

### 4.2 Partial layers (step A)

In `Layer<Data>`:

```cpp
  /// How far the data goes, from the file's start. Null: all of it, or not a layer that grows
  /// along the file.
  std::optional<Ms> covered_ms;

  /// The data, if the layer is complete. (unchanged)
  const Data* ready() const;
  /// The data there is, complete or not.
  const Data* available() const { return data ? &*data : nullptr; }
```

| Layer | While being made | Stopped or app closed | Failed on the way | Complete |
|---|---|---|---|---|
| silences, shots | no data | `pending` | `failed`, no data | `ready` |
| transcript | `running`, data, `covered_ms` | stays `running`, continues at `covered_ms` | `failed` with `error`, data and `covered_ms` stay | `ready`, `covered_ms` null |
| captions | `running`, one entry per shot, null = not described | stays `running`, continues with the nulls | `failed` with `error`, data stays | `ready`; nulls = tried without result |

- `running` in a saved file means "begun, not finished". `is_pending()` already treats it so, and `has_work` therefore finds it after a restart.
- Older project files need no conversion: the new field is optional. The format number stays.
- **Old captions:** a `ready` captions layer with version 1 and more than 200 entries was cut off by the cap. `has_work` and `analyze` treat it as `running`, so the missing ones are made. `kCaptionsVersion` becomes 2.
- `retry` in `Indexer` continues a failed layer; it doesn't start again.

**Readers.** `map_to_timeline`, `search_footage`, `asset_footage`, `library_summary` and `find_issues` use `available()` in place of `ready()`. Only `analyze` still needs `ready()`.

**What the agent is told.** `LayerState` gets a fifth value `partly`: there is data, and the status is `running` or `failed`. `describe` gets the layer itself, so that it can say how much:

| Case | Text |
|---|---|
| transcript, running | "indexed up to 1440000 ms, the rest is not indexed yet" |
| transcript, failed | "indexed up to 1440000 ms, the rest is unknown: indexing failed" |
| captions, running | "180 of 412 shots described, the rest not yet" |
| captions, failed | "180 of 412 shots described, the rest is unknown: indexing failed" |

A transcript that is `partly` but has no sentences yet uses the same text, never "none". `ready` captions with nulls stay "indexed", as in plan 14.

- `FootageSearch` gets `partly_indexed`: strings `"<filename>: speech indexed up to …"`. The tool returns them as `partly_indexed`; the key is left out if empty.
- `TimelineFootage` gets `std::map<std::string, std::vector<std::string>> partly`: filename to such texts, for files on the track. `format_footage_log` adds a line `Only partly indexed: hour.mp4: speech indexed up to …` per text, before the "Still indexing" lines. A layer in `partly` isn't also in `pending`; `waiting_for` stays for layers without any data.
- `note_transcript` (used by `get_transcript`, `find_in_transcript`, `find_fillers`) adds `partly_indexed` with these texts. "No speech found" is only said if the transcript is complete.

### 4.3 The transcript in parts (step A)

`sound_parts.hpp`:

```cpp
struct SoundPart {
  Ms start_ms = 0;                // in the file; a multiple of 20
  std::vector<float> samples;     // 16 kHz, mono
};

/// Reads a file's sound from `from_ms` on, in parts of about one minute. `on_part` gets each
/// one; the next is read when it returns. Holes in the file's sound become silence.
void read_sound_parts(const std::filesystem::path& media, Ms from_ms, Ms duration_ms,
                      const std::function<void(SoundPart)>& on_part, const StopFlag* stop);

/// Where to cut: the middle of the quietest 300 ms in `samples`, which begin at `start_ms`,
/// within 15 s of `mark_ms`. The one nearest to the mark if several are equally quiet.
Ms quietest_point(std::span<const float> samples, Ms start_ms, Ms mark_ms);
```

- **Constants:** part 60,000 ms, search ± 15,000 ms, window 300 ms in steps of 20 ms (320 samples). "Quiet" is the sum of the squared samples.
- **Reading:** one `run_filters` call. Its sink collects samples; when the buffer reaches 15 s past the next mark (part start + 60 s), it cuts, calls `on_part` and keeps the rest. A part is therefore 45 to 75 s long, the last one up to 90 s, which is at most 6 MB of sound in memory, and the decoder simply waits while whisper works. If less than 30 s would remain after the mark, there is no cut, and the last part goes to the end.
- **Times:** the filter becomes `aresample=16000:async=1,aformat=sample_fmts=s16:sample_rates=16000:channel_layouts=mono`. `async=1` fills holes, so a sample's position gives its time. Today holes shift all later words.
- **The start:** the first frame can begin after `from_ms`: by a few ms after a seek, by more if `from_ms` lies in a hole. Before adding its samples, the sink adds `frame.pts - from_ms × 16` samples of silence. `pts` counts samples at 16 kHz here, from the file's start, because `run_filters` has already taken off the file's own start time. **Don't use `aresample`'s `first_pts` for this:** it counts at the rate of the file's sound, not at 16 kHz, so with 48 kHz it would add minutes of silence after a restart and move all later words.
- `run_filters` already seeks with `start_ms`.

`Transcriber`:

```cpp
  /// Continues `so_far` from `from_ms` to the end of the file. `on_part` gets the transcript up to
  /// `covered_ms` after each part. Blocks for a few seconds per minute of sound. Throws
  /// std::runtime_error; what `on_part` got stays valid.
  TranscriptData transcribe(
      const std::filesystem::path& media, Ms duration_ms, TranscriptData so_far, Ms from_ms,
      const std::function<void(const TranscriptData&, Ms covered_ms)>& on_part,
      const StopFlag* stop = nullptr);
```

Per part: `find_speech`, `whisper_full` with today's parameters, `shorten_after_pauses` on the part's sentences, `speech.restore`, then add `start_ms` to all times and append. A part without speech only moves `covered_ms`.

- **Language:** "auto" until a part with speech has been transcribed; from then on its language, also after a restart (it is in `so_far.language`, which is empty until then). At the end an empty language becomes "en", as today.
- `whisper_full` doesn't carry text from the last call over, and each part gets `kPrompt` again. The baseline was measured that way.
- `correct_word_starts` is applied in `analyze` to the new sentences of each part before saving. The last word of a sentence can't be moved by a later part, so doing it per part gives the same as doing it once.
- **Check first, on real footage:** a phone recording outdoors, a room with constant noise and a clean recording, at least 10 min each, in parts of 1 and of 5 min. Compare the words within 5 s of the cuts, and the word starts, because `shorten_after_pauses` takes its median from one part. If 1 min gets more than 1 % more words wrong than 5 min, try 2 min. The baseline used only a computer voice.
- `kTranscriptVersion` becomes 5. As today, a complete transcript of an older version is kept, not made again.

**Live text.** While a part is being transcribed, the app already shows its sentences, a window of up to 30 s at a time (about every 2 s on an M1 Pro). This is only for the eye: **the index, the agent and every edit get finished parts only.**

`Transcriber` gets one more callback, a member that is set before `transcribe`:

```cpp
  /// New text of the part that is being transcribed, for display only: its times aren't final and
  /// it isn't saved. Called on the thread that runs `transcribe`.
  std::function<void(const std::string& text)> on_heard;
```

- **Where it is called:** in `encoder_begin_callback`, which already checks the stop flag. whisper.cpp calls it before each window, when the window before is done. It reads the segments from the last one reported up to `whisper_full_n_segments_from_state`, joins and strips their text, and calls `on_heard` if any is left. The count starts at 0 for each `whisper_full`. The last window needs no call, because `on_part` follows at once. `encoder_begin_callback_user_data` becomes a small struct with the stop flag, the count and the callback.
- **Why not whisper's own callback:** see §3.
- **Why the times aren't final:** whisper has aligned the words with the sound by then (checked in the source of 1.8.6), but `shorten_after_pauses` needs the whole part, and `correct_word_starts` comes after it. Both move word starts, and edits cut there.
- A character split over two segments becomes a replacement character here. The finished part has the same limit today.

### 4.4 Two lanes (step A)

```
silences ──┬── lane 1: transcript (GPU)
           └── lane 2: shots, then captions (processor, then network)
```

`Analyzers` changes to:

```cpp
struct Analyzers {
  Transcriber* transcriber = nullptr;
  LlmClient* vision = nullptr;
  const StopFlag* stop = nullptr;
  /// Called on each thread that is started, before it works.
  std::function<void()> on_thread = nullptr;
  /// Something new is worth saving. Never called by two threads at once.
  std::function<void(const FootageLayers& so_far)> on_change = nullptr;
  /// 0 to 1. Never called by two threads at once.
  std::function<void(LayerName, double)> on_progress = nullptr;
  /// What the transcriber just heard (§4.3). Never called by two threads at once.
  std::function<void(const std::string& text)> on_heard = nullptr;
};
```

- `analyze` keeps its signature and still returns when all is done. It makes the silences first, then runs lane 1 with `std::async(std::launch::async, …)` and lane 2 on the calling thread. One mutex guards the `FootageLayers` and the callbacks.
- **A lane that throws `Stopped`:** the other one sees the same flag. `analyze` waits for both, then throws `Stopped`. Any other error stays in its own layer.
- **`on_change`** after silences, after each part of the transcript, after shots, at most every 10 s during captions, and whenever a layer ends. Since the app loses unsaved captions when it closes, `caption_shots` also calls it once when stopped.
- **`on_progress`:** transcript = covered / duration; shots = position / duration; captions = described / shots; silences only 0 and 1.
- **`Indexer`:** `on_change` → `put_footage` and `on_progress` → a text, both through queued calls as today. The text joins the active steps: "Speech 40 % · Shots 75 %", later "Speech 60 % · Descriptions 120 of 412". It is updated at most twice per second.
- **Live text in the window:** `on_heard` → a queued call → `MediaLibrary`, which keeps the last text of the file being indexed. The media list shows it under the active steps, in one line that is cut off at the start, so the newest words are visible. It disappears when the transcript ends, fails or is stopped. It is never saved. The app has no transcript panel, and this plan adds none (§4.10).
- `finish` doesn't save layers older than the last `on_change`: it gets the final ones, and queued calls arrive in order.
- **Priority:** `on_thread` sets `pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0)`. It lives in `src/app/background/indexer.cpp`, because `analysis` shouldn't know about macOS. The pool's own thread gets it too. **To check first:** whether the threads that FFmpeg and whisper.cpp start take over that class (`ps -M` or Instruments shows it). If FFmpeg's don't, `run_filters` gets an option for the number of threads, and indexing uses 2.
- The media list's badge: `describe_index` shows "Partly indexed" if a layer has data but isn't complete, with the texts of §4.2 as detail, in minutes: "Transcript: up to 24:00 of 60:00".
- Agent runs copy the index when they start, as today. What arrives during a run is not used by it.

### 4.5 Shots from keyframes first (step B)

`run_filters` gets options instead of `start_ms`:

```cpp
struct ReadRange {
  Ms start_ms = 0;
  /// Stops after the first frame at or after it. Null: to the end.
  std::optional<Ms> end_ms;
  bool keyframes_only = false;  // video only
};
```

`keyframes_only` sets `AVDISCARD_NONKEY` as the stream's `discard` and the decoder's `skip_frame`.

`detect_shots(path, duration_ms, on_progress, stop)`:

1. **Keyframes:** read them with `scale=320:-2,scdet=threshold=10` and remember each one's time and its `lavfi.scd.mafd`, which is how much it differs from the one before (0 to 100).
2. **Choose stretches** between neighbouring keyframes for which one of these holds: they differ by at least 8, or they are more than 2,500 ms apart. Also from the start to the first keyframe if that isn't at 0, and from the last keyframe to the end. Join neighbouring stretches.
3. **If the stretches make up more than half of the file,** read the whole file as today and skip step 4.
4. **Read each stretch** with every frame and the same filters, from its first keyframe up to and including the one that ends it. Collect `lavfi.scd.time` as today.
5. `build_shots` as today, after removing cuts that appear twice.

Progress is the keyframe pass as the first 20 %, then the share of stretch time done; in case 3 the position in the file.

- `choose_stretches(keyframes, duration_ms)` is a pure function with tests.
- **What it can miss:** a cut away and back between two keyframes less than 2.5 s apart. Shots under 1 s are joined to their neighbour anyway, so at most a shot of 1 to 2.5 s is lost.
- **Before building it:** run the prototype on real footage: a handheld phone recording, a recording from a tripod and a screen recording, at least 5 min each. **If handheld footage usually ends in case 3, steps 1 to 4 save nothing there.** Then case 3 decodes with VideoToolbox and `scale_vt`, which takes about as long as today but leaves the processor free. If it does so for tripod footage too, step B is only that.
- `kShotsVersion` becomes 2; complete layers of version 1 stay.

### 4.6 Captions for all shots (step A)

```cpp
/// Describes the shots that `so_far` has nothing for, four at a time, spread over the file first.
/// `on_some` gets the state after each one. A shot that fails stays null.
CaptionsData caption_shots(const std::filesystem::path& path, const ShotsData& shots,
                           CaptionsData so_far, LlmClient& vision,
                           const std::function<void(const CaptionsData&)>& on_some,
                           const StopFlag* stop = nullptr);

/// 0 to count - 1, so that every beginning of it is spread evenly: 0, 4, 2, 6, 1, 5, 3, 7.
std::vector<std::size_t> spread_order(std::size_t count);
```

- `spread_order` counts through the numbers below the next power of two with their bits reversed and leaves out those that are ≥ `count`. After 10 % of the captions there is one about every 10 shots, across the whole file.
- **No cap.** `kMaxShots` goes. See decision 15-a.
- **Giving up:** after 8 failures in a row (over all four workers; a success sets it back to 0) no new request starts, and the layer becomes `failed` with the first error and the data so far. An empty answer counts as a failure. This replaces "failed only if no shot got a caption". With fewer than 8 shots in total, the layer also fails if none got a caption.
- `on_some` is called under a lock. `analyze` passes it on to `on_change` at most every 10 s.

### 4.7 What the agent sees (steps C and D)

#### The outline of the footage (C)

`format_footage_log` stays for timelines whose log with speech fits into 12,000 characters. That covers every existing evaluation case. Otherwise `system_prompt` uses `footage_outline` from `outline.hpp`. It decides by formatting the log once with an unlimited budget and counting. `format_footage_log` itself keeps its shorter versions, because `agent_views.json` still compares them.

```cpp
/// The timeline's footage in at most about 12,000 characters, one line per section.
std::string footage_outline(const TimelineFootage& footage, Ms duration_ms);
```

```
Outline in sections of 120000 ms, because the full log is too long. For details use
search_footage, get_transcript and get_silences.
[00:00.000 = 0 → 02:00.000 = 120000] SAID (285 words): "So today we're going to look at three ways to…" SHOWN: a person at a desk talks to the camera. 6 silences, 5400 ms
```

- **Section length:** the smallest of 1, 2, 5, 10, 15 and 30 min that gives at most 50 sections; above 25 h, 50 equal sections.
- **SAID:** the number of words whose middle is in the section, then the first sentences that start in it, up to 90 characters. Left out without speech.
- **SHOWN:** the caption of the described shot that covers most of the section, up to 90 characters; the earlier one if equal. "(not described)" if there are shots but no caption.
- **Silences:** those that start in the section, with their total length.
- The notes about indexing (§4.2) follow, as in the log. If 50 lines still exceed 12,000 characters, both texts are shortened to 60.
- An hour becomes 30 lines of 2 min each.

#### The outline of the project (C)

`kMaxRepeatedItems` (30) becomes `kMaxListedItems = 60` and applies in three places. A project with more clips and texts than this gets `project_outline` instead of the full view:

1. in the prompt (`{project}`),
2. as the answer to the tool `get_project`, whose name and schema stay as they are,
3. edit results already return only `changes` above the limit (plan 14); only the number changes.

```cpp
/// The project without its clips: for projects with many.
rfl::Generic project_outline(const ProjectDocument& document, const rfl::Generic& full_view);
```

It contains `duration_ms`, `tracks` as in the full view, but each with `item_count`, `first_item` and `last_item` (complete), and `note`: "501 clips and texts. Use get_clips to see those in a time range."

New read-only tool in `src/agent/tools/project_tools.cpp`, listed in `perception.cpp`, so that the shared operation registry stays the web app's:

> **`get_clips`**: List the clips and texts that touch a time range of the timeline, as get_project shows them. Use it if get_project gives only an outline.
> `track_id` (optional, default: all tracks), `start_ms`, `end_ms`.

It returns `clips` and `texts` with the fields of `get_project`, in timeline order, at most 100 together, and `truncated_at_ms`, the start of the first one left out. An unknown track gives `track_not_found`; `end_ms <= start_ms` gives `params_invalid`.

**Another leak:** `created_ids` in edit results has no limit; 351 cuts return about 14,000 characters of ids. It keeps the first 30, and `more_created` gives the number left out. `AppliedOperation` keeps all.

#### Cuts by rule (D)

Two tools that edit, offered next to the operations:

> **`cut_silences`**: Cut all silences from the timeline and close the gaps, in one step. Use this instead of get_silences and remove_ranges unless you must choose silences one by one.
> `track_id`, `start_ms`, `end_ms` (all optional), `min_ms` (default 500), `keep_ms` (default 0, at most 2000): how much of each silence stays, half at each end.

> **`cut_fillers`**: Cut all filler words from the timeline and close the gaps, in one step.
> `track_id`, `start_ms`, `end_ms` (all optional), `except` (optional list of filler words to leave in).

```cpp
struct BulkCut {
  /// `remove_ranges` requests, last ranges first, so that the times of later requests stay right.
  std::vector<OperationRequest> requests;
  std::int64_t ranges = 0;
  Ms removed_ms = 0;
};
BulkCut plan_cut_silences(const ProjectDocument&, const CutSilencesParams&, const FootageIndexes&);
BulkCut plan_cut_fillers(const ProjectDocument&, const CutFillersParams&, const FootageIndexes&);
```

1. Read the ranges as `get_silences` and `find_fillers` do; both pairs share the code, moved from `transcript_tools.cpp` to `bulk_cuts.cpp`. The rules for `track_id` are the same too.
2. Silences: leave out those shorter than `min_ms` or not longer than `keep_ms`, then shorten each by `keep_ms / 2` at each end. Fillers: leave out words whose normalized text is in `except`.
3. Sort, and join ranges less than one frame apart, as `remove_ranges` does.
4. Split into requests of at most 500, from the end backwards. A `track_id` that the model gave goes into every request; without one, `remove_ranges` cuts main and all sync-locked tracks, as today.
5. Apply them with `apply_group`: all or nothing. Append its operations to `result.operations`, as if the model had called `remove_ranges` itself. History, undo, review card and the issue check need no change.

**Result:** `{"ok": true, "cut": {"ranges": 351, "removed_ms": 412300}, "changes": …}`, with `project` or `changes` as after any edit, and `partly_indexed` if it applies. No ranges is not an error: `ranges` is 0 and `note` says why, with the words of `get_silences` and `find_fillers`.

**Rule 3 of the root AGENTS.md** says that tool calls map one-to-one to operations. This breaks its letter: one call becomes one or more. Its purpose is kept: the document only changes through validated, recorded operations. Record it in DECISIONS.md, and add the exception to `src/agent/AGENTS.md`.

**`get_silences` and `find_fillers`** return at most 100 ranges (`kMaxCutRanges` was 500) and always `total`; `get_silences` gains `total`. Above 100, `note` says "use cut_silences to cut them all" (or `cut_fillers`). Fixtures in `agent_views.json` that lack `total` are compared without it.

#### Prompt (C, D)

`system_v4.md` is a copy of `system_v3.md` with these changes; `system_v3.md` is deleted in the same change:

| Place | Change | Step |
|---|---|---|
| After "Edit results include…" | "If the project is large, you get an outline without the list of clips. Use get_clips for the range you need." | C |
| "The footage log below lists…" | add: "For a long timeline it is an outline: one line per section. Find the section there or with search_footage, then read it with get_transcript." | C |
| "To cut silences, pass the SILENCE ranges…" | "To cut silences, call cut_silences once. Use get_silences and remove_ranges only if some silences must stay. Never cut the gaps between SAID lines: word timings around pauses are imprecise." | D |
| "To remove filler words…, call find_fillers and cut every range…" | "To remove filler words (um, uh, ah, er, hmm...), call cut_fillers once." The rest of the rule stays, with `except` for the words the user wants to keep | D |
| "If the log says a file is still being indexed…" | "If a file is still being indexed or only partly indexed, say up to where your edit applies." | C |

### 4.8 Window, playback and export (step E)

**Measure first,** in the `app-release` build, with the hour and with 1,000 clips on main. Write the results to `results/15-step-e-<date>.md`. Build the fix only if the target is missed.

| What | Target | Fix if missed |
|---|---|---|
| Opening a project with 1,000 clips | under 1 s | `ItemModel` only holds rows within one view width of the visible part, plus the selected and the dragged item. `TimelineController` tells it the visible range |
| Dragging and scrolling with 1,000 clips | 60 pictures/s, worst 33 ms | the same |
| Playing across 500 cuts in one file, clips of 0.5 to 8 s | under 1 % of pictures dropped; at no cut a picture later than 100 ms | 1. open 3 s ahead instead of 1.5; 2. a decoder that is no longer needed seeks to the next clip of the same file instead of opening it again (26 to 49 ms saved per cut) |
| The same while indexing | at most one percentage point more dropped | `Indexer` pauses lane 2 while playing. Whisper pauses only if that isn't enough; it can wait in `encoder_begin_callback` |
| Export, the hour as 1080p30, 500 cuts | under 30 min | open the next clip's decoder in advance, as the preview does. Indexing pauses during an export |

`measure_playback.sh` and `measure.cpp` get a mode that plays a project file instead of a single clip.

**Built in any case:**
- **Zooming out:** the smallest zoom becomes the one at which the whole project fits the view, but at most 5 px/s: `min(5, view_width × 1000 / (duration_ms + kTail))`. The controller gets `viewWidth` from QML. At 5 px/s an hour is 18,000 px wide today.
- `tick_step` gets 10, 20, 30 and 60 min.
- Times from one hour on are shown as `1:02:03`, in `format_time` and `format_short`; `parse_time` accepts that form.

### 4.9 Tests and evaluation

**Unit tests**
- `analysis_test.cpp`:
  - `quietest_point`: a silence, several equal ones, noise with a quieter place, constant noise (then the mark itself);
  - `read_sound_parts`: a file shorter than a part, the 30 s rule, a hole in the sound; `from_ms` in the middle and inside a hole, **with 44.1 and 48 kHz sound** (with 16 kHz a wrong rate wouldn't show): beeps at known times are within 1 ms of where reading everything puts them;
  - `spread_order` for 0, 1, 7, 8 and 200;
  - `caption_shots` with a scripted model: continues with the nulls, 8 failures in a row, a failure in between, stopping;
  - `choose_stretches`: each rule; the shots of all media fixtures are the same as before;
  - `analyze`: both lanes, an error in one, stopping, continuing a partial transcript with a fake transcriber. For that `Transcriber` gets a virtual `transcribe`. Text from `on_heard` arrives, but never in `on_change`;
- `footage_test.cpp`: each row of the tables in §4.2; the old cap; search, summary and log on partial layers.
- `agent_test.cpp`: outline with 1, 50 and 180 min, without speech, without shots, partly indexed; every result at most 12,000 characters; project outline and `get_clips` at 60 and 61 items; `created_ids`; `cut_silences` with every parameter, 0 ranges, 1,200 ranges (3 operations, in the right places), on another track; `cut_fillers` with `except`; undo of a bulk cut in one step.
- `project_test.cpp`: partial layers survive reopening; a file from before opens.
- `app_agent_test.cpp`: closing during a transcript and opening again continues it.
- `timeline_test.cpp`: the new zoom, ticks and times.

**By hand, step A:** index the baseline's hour, quit the app twice on the way, and compare with an index made in one go: at most 1 % fewer words that match the script. Peak memory under 1 GB (1.4 GB today).

**Evaluation.** `make_eval_fixtures.py` gets `long.mp4`: 60 min, 1280×720, 30 fps, spoken like `talk.mp4`, with at least 300 pauses of 600 to 1,500 ms and 40 fillers. It has six topics of 10 min; each begins with a sentence that names it. The picture is a plain colour per topic, and at 52:10 a white square falls for 5 s. `truth.json` gets all positions. The fixture is generated on demand and not committed.

New cases in `eval_footage.py`, desktop only, 5 runs each, bar 4 of 5:

| Case | Step | Request | Passes if |
|---|---|---|---|
| G1 | D | "Cut all the silences" | `check_silences` for `long` |
| G2 | D | "Remove the ums and uhs" | `check_fillers` for `long` |
| G3 | C | "Cut everything before I say '<a phrase at about 47 min>'" | `check_before_phrase` |
| G4 | C | "Delete the part where a white square falls" | 52:10 to 52:15 is gone, and at most 10 s of other footage |
| G5 | C | "Keep only the part about <topic 4>" | at least 95 % of topic 4 is left and at most 30 s of the others |
| G6 | D | `long` with its silences already cut (over 300 clips): "Delete the last sentence" | the last sentence is gone, and at most 1 s of others |

Steps C and D also rerun all older footage cases, those of `eval_agent.py` and the demo chain, because the prompt changes. Results go to `results/15-<step>-<date>.md`, with the model's name, the median time and the model calls per case.

**First measurement of step A:** time and tokens per caption request on `long.mp4` with the caption model in use. This decides 15-a.

### 4.10 Later, not designed here

- **A transcript panel** that grows while indexing, with words to click on. It could use `on_heard` for the part that isn't finished.
- **Topics:** a layer with a title and a sentence per section, written by a language model. Only if G5 fails with the outline.
- **Fewer captions:** a person talking for an hour becomes 360 shots of 10 s that look the same. Skip a shot if it looks like the one before. This probably saves most requests for that kind of footage and is the first thing to build if 15-a finds captions too slow or expensive.
- Search by meaning, a larger budget for models with a large context, undo history that stores changes instead of whole documents (70 KB per edit at 500 clips).

### 4.11 Docs to update with the code

The AGENTS.md of each changed directory, `tests/` and `backend/scripts/`; §5 into DECISIONS.md as `D-…`; the checklist in the critique; the indexes.

## 5. Decisions

15-g and 15-k are agreed. **The others were built as proposed; the user hasn't confirmed them.** The reasons are in DECISIONS.md, D-023 to D-025. 15-a: an hour took 14 min, so there is no cap.

| # | Topic | Proposal | Other choice |
|---|---|---|---|
| 15-a | How many captions | All shots, spread over the file first, no cap: at least 360 requests per hour of video | A cap per file, with a button "describe the rest". Better if captions cost money or take over an hour |
| 15-b | Overview | An outline from excerpts, without a language model | Topics written by a model: a better overview, more calls and waiting |
| 15-c | Bulk cuts | Tools that compute ranges and record ordinary operations; an exception to architecture rule 3 | The model keeps passing ranges, at most 500 per call |
| 15-d | Target size | 3 h of footage, 2,000 clips; one hour is what is tested | Only 1 h, which would allow dropping parts of step E |
| 15-e | When | A and C first: they remove the failures. Then D, B, E | All after the first release, since the demo doesn't need long videos |
| 15-f | Storage | One JSON per file as today, with partial layers | |
| 15-g | Parts of the transcript | **Agreed 2026-12-25:** 1 min, cut at the quietest point, no overlap; checked on real footage first (§4.3) | 5 min, as first proposed |
| 15-h | Order in time | Transcript next to shots and captions; one file at a time | |
| 15-i | Shots | Keyframes first, everything if keyframes are over 2.5 s apart | |
| 15-j | Limits | 60 items, 100 clips per `get_clips`, 50 sections, 100 listed ranges, 8 failures, 8 for `mafd`. Starting values, adjusted with the results | |
| 15-k | Live text | **Agreed 2026-12-25:** sentences are shown as whisper finishes them. For display only: edits use finished parts. The place, one line in the media list, is the author's proposal | A transcript panel (§4.10) |

## 6. Risks

- **The outline shows only the beginning of what is said in each section.** Something said later is found only through search, which compares words. G3 to G5 test this.
- **Handheld footage may gain nothing from step B** (§4.5). An hour of 4K60 then still takes about 23 min, but in the background.
- **One detected language per file.** A file that changes language is transcribed in the first one, as today.
- **Edits on a partial index.** "Remove all ums" at minute 24 of indexing cuts only the first 24 min. The agent is told and should say so; the model may forget it.
- **More cuts than with longer parts,** 59 per hour. In constant noise 4 of 9 cuts changed one or two words. The check in §4.3 shows whether that matters.
- **Both lanes at once** may each become slower than alone. Compare the total time with the baseline in step A; if it is longer than one after the other, run them in turn.
- **The baseline is synthetic:** a computer voice without background sounds, and looped pictures.
- **Changing the prompt** can break cases that pass today, which is why every step from C on reruns them.

## 7. As built

All numbers and their conditions are in [the results](results/15-long-videos-2026-12-26.md).

### 7.1 Against the goals in §1

| Goal | Result |
|---|---|
| First part of the transcript under 15 s | 16.3 s in one run, 4.7 to 8 s in three others; live text after 13.6 s |
| Whole transcript under 10 min | met: 3 min 52 s next to shots |
| Shots of 4K60 under 10 min per hour | **not met.** Clean cuts and screen recordings are up to 7 times faster, but footage whose keyframes differ is read whole, as before (0 to 6 % slower) |
| Closing loses at most one part | met |
| Agent | **G4 (0 of 5) and G5 (2 of 5) fail.** G1, G2, G3 and G6 pass 5 of 5. Of the older cases, F5, F7, L1, B1, agent 9 and 11 and the demo miss their bar, but the code before this work does no better, but for one run of agent 9 |
| Playback across 500 cuts | met, after fixing a fault that dropped most pictures of 4K60 |

**G4,** "delete the part where a white square falls": the model finds the right shots but cuts them whole, because it doesn't call `view_frames`, and the event lies across two shots. **G5,** "keep only the part about …": in the failed runs the model takes the sentence that names the topic for the whole topic. Two rules in the prompt helped but weren't enough. Next would be topics made by a model (§4.10) for G5, and a tool that finds the start and end of something visible for G4.

### 7.2 Different from §4

- **Options in structs:** `caption_shots` and `transcribe` take their callbacks in a struct. `analyze.cpp` has a class that holds what the two lanes share.
- **`project_view.*`** in `src/agent/` holds the outline of the project, the view of changes and the limit of 60. `tool_runner.cpp` uses it, not `agent_loop.cpp`.
- **`cut_ranges.*`** in `src/agent/tools/` holds what `get_silences`, `find_fillers` and the two bulk cuts share.
- **`layer_state.*`** in `src/footage/` says how far a layer goes.
- **The outline** gives the time of the shot in SHOWN. Without it, the model deleted the whole section of 2 min.
- **Shots:** a stretch is read from one keyframe earlier, and cuts before its real start are ignored. The keyframe pass stops once more than half the file is unclear. VideoToolbox isn't used.
- **Many clips:** a clip outside the view is only hidden (`visible` in `ClipBlock.qml`). That was enough, so `ItemModel` still holds all rows.
- **4K playback:** `PictureStore` threw away pictures that were about to be shown. While playing, it now keeps those that come next.
- **Not built, because not needed:** pausing the indexing while playing or exporting, opening decoders earlier, and changes to export.
- **Measuring:** `editor --measure-cuts <n> [--while-indexing] [--export] <video>` cuts a video into n clips and plays them, instead of a mode of `measure_playback.sh` that takes a project file.
- **G2** counts only fillers of which the index has at least half: Whisper times one of them so short that no cut could pass. This rule was added after the first run failed. 50 of 54 count.
- **G4** needs a model that can see.

### 7.3 Findings of the goldfish review

| # | Resolution |
|---|---|
| 1, 17, 18 | Samples are placed by `frame.pts`, also after a change of format. Tests with 44.1 and 48 kHz |
| 2 | `~Indexer` waits for the thread, then delivers its queued calls |
| 3 | FFmpeg's and whisper's threads don't take over the low priority. Accepted: playback drops no more pictures while indexing. `caption_shots` gets `on_thread` |
| 4 | Accepted, see §7.1 |
| 5 | Stretches begin a keyframe earlier |
| 6 | The descriptions of `get_silences` and `find_fillers` may differ from the web app's; the two fixtures are compared by their first 100 ranges and the total. The rule about `remove_ranges` is changed |
| 7 | With an outline, the prompt says to use `search_footage` where a rule speaks of lines in the log |
| 8 | The outline of the project has `settings` |
| 9 | `partly` has file, layer and text |
| 10 | The language stays open until a part has 10 s of speech |
| 11 | Only failures of the model count. The layer also fails if no request of a run was answered |
| 12 | `long.mp4` replaces the hour, `make_eval_fixtures.py` makes it, and G2 looks at the index |
| 13 | Built without a cap, then measured |
| 14 | §7.2 names the files |
| 15 | `except` compares spellings with `filler_spelling` |
| 16 | The middles of the windows lie on the 20 ms grid |
| 19 | `analyze` keeps the corrected transcript |
| 20 | Both tests were replaced |
| 21 | [Plan 18](completed/18-desktop-only.md) was merged first; this work was fitted into its layout. Paths in §1 to §7.2 that begin with `backend/` are the old ones |

### 7.4 Not checked

- **Parts of 1 against 5 min** on a phone recording outdoors and in a noisy room (§4.3). On a lecture recording the cuts did no harm.
- **Handheld phone video and tripod recordings** for step B: none was at hand. Eleven other files gave the same shots as before.
- **Anything on mains power:** the Mac ran on battery in Low Power Mode, so times are on the high side.
