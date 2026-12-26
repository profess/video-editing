# Critique: long videos (1 hour and up)

**Status: ANSWERED by [plan 15](../15-long-videos.md), built 2026-12-26 ([results](../results/15-long-videos-2026-12-26.md)), written 2026-12-20.** This is a review, not a spec: where the two differ, plan 15 applies. Its times in §2 are estimates for the web app; [the baseline](../results/15-long-video-baseline-2026-12-22.md) has measured ones for the desktop app. It covers the current web app and the design in [12-desktop-migration.md](../completed/12-desktop-migration.md), which ports the same indexing and agent design.

## 1. Conclusion

The core design scales: the document stores references to media, operations are pure, and the footage index is stored in source time, so edits never require re-indexing. **The analysis pipeline and the way the agent reads the index do not scale.** A 1-hour video would take roughly 30 minutes to over 2 hours to index, its later part would have no captions, and the agent would not see most of it in its prompt.

The desktop migration removes several media bottlenecks (§4), but as written it carries the indexing and agent problems (C1–C5) over to C++. It also has bottlenecks of its own (§4.2). Local analysis has no usage fees; captions and the agent are the recurring costs (§4.3).

## 2. Estimated time for a 1-hour video

**These are linear extrapolations, not measurements.** No long file has been tested. The indexing samples are synthetic 720p clips of about 30 s (`talk.mp4`, 28.9 s, 3 shots; `event.mp4`, 30.0 s, 4 shots); the media sample is a 63 s 720p, 24 fps upload. Everything ran in Docker on an Apple silicon Mac.

| Step | Recorded | Estimate for 1 hour | Notes |
|---|---|---|---|
| Silences | 0.1 s | under 1 min | |
| Transcript | 10.1–55.1 s | **21 min to 1 h 55 min** | faster-whisper `small` on CPU. The cause of the 5× spread between runs is not recorded |
| Shots | 0.6–2.1 s | 1–5 min | 720p; 4K decoding is slower |
| Captions | 5.6–99.7 s (`talk`), 13.1–26.0 s (`event`) | **5–20 min, over 1 h if the model server is slow** | Each clip is one batch of up to 4 parallel requests; the 200-shot cap (C2) means 50 batches |
| Preview proxy | 5.34× real time | 11 min | Separate media job |
| Export intermediate | 0.97× real time | 1 h, about 7 GB | Separate media job; 4K is far slower |

Sources: `plans/results/footage-eval-*.md`, [07-a3-media-layers-2026-12-01.md](https://github.com/profess/video-editing/blob/web-final/plans/results/07-a3-media-layers-2026-12-01.md).

## 3. Problems

Ordered by impact. "Carries over" says whether the desktop plan as written keeps the problem.

| # | Problem | Evidence | Effect on a 1-hour video | Carries over |
|---|---|---|---|---|
| C1 | **Indexing is sequential, all-or-nothing per layer, and not resumable.** Layers run one after another, and each is saved only when complete. A restart fails the job | `run_analyze_job` in `backend/app/jobs/handlers.py`; `fail_interrupted_analyses` in `backend/app/services/analysis.py` | Shots and captions wait for the whole transcript. A restart loses the layer in progress | Yes |
| C2 | **Captions stop after 200 shots** | `caption_max_shots` in `backend/app/config.py`; `caption_shots` in `backend/app/media/analysis/captions.py` | Shots last at most 10 s, so captions cover at most the first 33 minutes, and less with frequent cuts. The layer still reports `ready`, so nothing tells the user or the agent | Yes |
| C3 | **The agent's footage log is limited to 12 000 characters.** Over budget, it drops all speech, then truncates. No tool searches captions | `backend/app/agent/footage_log.py`; `backend/app/agent/perception.py` | At about 150 characters per captioned shot, the log ends after roughly 13 minutes. Speech and silences stay reachable through tools, but later visual content cannot be found | Yes |
| C4 | **Every successful edit returns the full project to the model** | `_Session.execute` in `backend/app/agent/loop.py`; `project_view` in `backend/app/operations/read_tools.py` | After hundreds of silence cuts, each result repeats hundreds of clips with ids and times. This risks overflowing the model's context or hitting the 300 s timeout | Yes |
| C5 | **Cut lists stop at 500 ranges** | `MAX_RANGES` in `remove_ranges.py`; `MAX_CUT_RANGES` in `perception.py` | An hour of speech can contain more than 500 pauses. "Cut all the silences" then needs several rounds, with times shifting after each one | Yes |
| C6 | **One analysis job at a time** | `analyze_concurrency = 1` | A second file waits for the first. On a shared server, so does every other user | Partly: no shared server, but multiple files still need a scheduling policy |
| C7 | **Size and length limits** | `max_upload_bytes` = 2 GiB; `render_max_duration_ms` = 10 min | An hour must average under about 4.8 Mbit/s to upload, and cannot be exported at all | No, if the desktop app sets no such limits |

## 4. What the desktop migration changes

- **Fixes:** no uploads, no proxies by default (D7), and no export intermediates. Editing could start as soon as a file is opened, if the engine spike passes.
- **May fix:** transcription speed. whisper.cpp can use the Apple GPU, but its speed and word-timing accuracy on our footage are unmeasured.
- **Does not address:** C1–C5. D10 ports the analyzers, agent loop, perception tools and footage log with their current behavior.
- **Is not tested:** the planned whisper.cpp spike uses only the demo footage, so it would not reveal a long-video problem.

### 4.1 Where the speedup comes from

**Most of the gain comes from running natively on macOS, not from C++.** The slow parts already run in compiled code (faster-whisper's engine is C++, FFmpeg is C). Expected gains, none measured:

| Step | Expected gain | Why |
|---|---|---|
| Transcript | Large | whisper.cpp can use the Apple GPU through Metal. faster-whisper cannot, and Docker containers on a Mac have no Metal access |
| Upload, proxies, export intermediates | Removed | The app reads the original file |
| Shots | Moderate | Hardware decoding is possible, but see B3 |
| Captions, agent replies | Almost none | The time goes to remote models. **Captions probably become the slowest indexing step** |

If faster transcription were the only goal, running the current Python backend outside Docker with whisper.cpp or mlx-whisper would get most of it without the rewrite. The rewrite is justified by the other goals: native playback, no uploads, and offline editing.

### 4.2 Further bottlenecks in the desktop plan

These come from reviewing the design; none has been observed.

| # | Bottleneck | Why it matters | Suggested change |
|---|---|---|---|
| B1 | **Playback across cuts** | Cutting the silences in an hour of speech can leave hundreds of cuts, each a jump within the file. A seek can decode up to about 120 frames (D7), so playback may stutter at every cut. Neither D9 nor the spike covers this | Decode the next clip ahead of time; test it in the spike |
| B2 | **Indexing competes with editing** | Transcription, shot detection, playback and export share the GPU, video decoder and memory. D9 has background threads but no priority rules | Slow down or pause indexing during playback and export |
| B3 | **Shot detection decodes every frame** | An hour at 60 fps is 216 000 frames. `scdet` runs on the CPU, so hardware-decoded frames must also be copied back from the GPU | Check keyframes first or sample fewer frames, accepting less precise cuts |
| B4 | **Edits run on the UI thread** (D9) | A 500-range cut on a large project could briefly freeze the interface | Measure it; draw only the visible part of the timeline |
| B5 | **Export speed has no target** | An hour-long export is a main use case here, and the spike does not measure export | Set a target and measure it |

### 4.3 Running costs

Local work has no usage fees: it runs on the user's own Mac, not on rented GPUs. The recurring costs are the remote models.

| Item | Cost |
|---|---|
| Transcript, silences, shots, preview, export | No fee. Uses the Mac's power, plus a one-time Whisper model download (roughly 500 MB for `small`) |
| Captions | Remote vision model. A fully captioned hour is at least 360 requests and 1 440 images (shots last at most 10 s, 4 frames each) |
| Agent edits | Remote LLM, up to 16 calls per request. C4 makes each call larger on long projects |
| Gateway (D4) | Small hosting cost, since it only relays requests |
| Apple Developer Program | $99 per year, needed for notarization |

- **Rough caption cost with a paid provider:** about half a million tokens per hour of video, so cents on a cheap vision model and possibly a dollar or more on a premium one. This is a guess; check it against real token counts and current prices.
- **The agent is the less predictable cost,** because it grows with use. D4's per-user limits are what bound it.
- **Unknown: whether NRP's terms allow a publicly released app.** If not, captions and the agent need a paid provider.
- Lazy captions (§5, item 4) reduce both the wait and the cost.

## 5. Recommendations

Proposed targets for a 1-hour video, to be confirmed by measurement:

| Target | Value |
|---|---|
| Editing available | immediately after import |
| First index results | under 1 minute |
| Full transcript | under 10 minutes |

1. **Never block editing on indexing.** Show progress and coverage per layer, such as "transcribed to 24:00".
2. **Index in chunks** of about 5 minutes and save each one. Start near the playhead and resume after a restart. Chunks need a small overlap so words at the boundaries are not cut or duplicated. *(C1)*
3. **Run independent layers in parallel.** Transcript, silences and shots do not depend on each other; captions need only the shots found so far. *(C1)*
4. **Caption lazily.** Caption coarsely across the whole file first, then in detail where the user or agent looks. Report partial coverage instead of `ready`. *(C2)*
5. **Give the agent an overview plus search.** Replace the full log with section summaries, and add a `search_footage` tool over captions and speech. *(C3)*
6. **Return compact edit results:** what changed, the new ids and the new duration. The agent can call `get_project` for more. *(C4)*
7. **Cut silences and fillers by rule,** for example one operation taking a minimum length, so the model does not copy hundreds of ranges. Operations are pure and see only the document and asset facts, so the design must decide how the index reaches them. *(C4, C5)*

Items 5–7 change the agent's prompt and tool contract, so both agent evaluations must be re-run.

## 6. What to settle in plan 12

- [ ] Accept or change the targets in §5.
- [x] (with a generated hour) Add a real 1-hour file to the whisper.cpp spike. Measure total time, time to first result, memory use, and word timing at chunk boundaries.
- [x] Add a 1-hour file to the engine spike: seeking and scrubbing, playback across about 500 cuts (B1), the same playback while indexing runs (B2), and export speed (B5).
- [x] (indexing has low priority) Decide the priority rules between indexing, playback and export (B2).
- [ ] Check whether NRP's terms allow a public release; if not, choose a provider and estimate the cost from real token counts (§4.3).
- [x] (after the port) Decide whether C1–C5 are fixed during the port or after parity. **Recommendation:** design chunked, resumable index storage (C1) before porting the analyzers, because it changes the stored data. The agent changes (C3–C5) can follow parity, so the port can first be compared with the Python reference.
- [ ] Decide whether long videos are part of desktop v1. D13 defines v1 as the steps in `DEMO.md`, which do not cover them.
