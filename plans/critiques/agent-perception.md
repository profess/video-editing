# Critique: what the agent knows about the footage

**Status: ANSWERED by [plan 14](../completed/14-agent-perception.md) (2026-12-22), written 2026-12-20.** This is a review, not a spec: where the two differ, plan 14 applies. It covers the current web app and the design in [12-desktop-migration.md](../completed/12-desktop-migration.md), which ports the same agent. Related: [long-videos.md](long-videos.md) (scale and speed), [10-editing-toolkit.md](../10-editing-toolkit.md) (beats, loudness, motion, highlights), [capability-roadmap.md](../capability-roadmap.md).

## 1. Conclusion

Extracting more information from the footage is only part of the problem. The larger gaps are that the agent **cannot see inside most of the library before editing** and **cannot check its work afterward**. It also has no notion of which material is good or what the user is trying to make.

Fix these before adding many new signals. The recommended model setup is a light vision model that watches and a strong model that edits and can ask it questions (§5.1). The first gap is cheap to close, because the data is already stored.

## 2. What the agent has today

| Source | Content | Limits |
|---|---|---|
| Footage log (in the prompt) | Shots with captions, speech, silences | Main track only, 12 000 characters |
| Perception tools | `get_transcript`, `find_in_transcript`, `get_silences`, `find_fillers` | Clips on the timeline only, one track per call |
| `view_frames` | Frames of the source video | Off by default (`LLM_AGENT_VISION=false`). Clips on the timeline only, without text overlays |
| Asset list | Filename, duration, size, frame rate, has audio/video | Nothing about the content |

Captions describe 4 frames per shot, so quick events between those frames can be missed.

## 3. Main gaps

Ordered by impact.

| # | Gap | Evidence | Effect | Planned? |
|---|---|---|---|---|
| P1 | **Clips that are not on the timeline are opaque.** Every file is indexed, but the index reaches the agent only through clips on the timeline | `map_to_timeline` in `backend/app/domain/footage.py`; `asset_view` in `backend/app/operations/read_tools.py` | "Pick the best B-roll" is mostly a guess from filenames | Partly: plan 10's `find_highlights` covers library videos, but ranks only by loudness and motion |
| P2 | **The agent never reviews its result** | `view_frames` shows source frames only; `backend/app/agent/loop.py` ends when the model stops calling tools | Cut-off words, awkward jumps and badly placed text go unnoticed | Partly: 07 G25 plans a tool that renders timeline frames (phase B), but plan 10 (O8) leaves it open and recommends "later". The checks without vision are not planned |
| P3 | **It cannot judge quality.** It knows what was said, not that a line was said three times and the last take was best | No analyzer or tool for it | Weak at the most useful edits for talking videos: removing retakes and false starts, finding strong lines | Roadmap §10 lists it; no plan covers it |
| P4 | **It does not know the goal.** A short social clip and a lecture need different pacing | The agent gets the user's request, the project, the assets and the footage log; no field holds a brief | Choices are generic, or depend on the user repeating themselves | No |

## 4. Missing signals

| Signal | What it enables | Planned? |
|---|---|---|
| Beats | Cutting to music | Plan 10, M2. Audio-only files only |
| Loudness, motion | Finding intense moments; even levels | Plan 10, M2 |
| Faces | Vertical reframing, keeping text off faces | [07-foundations.md](https://github.com/profess/video-editing/blob/web-final/plans/07-foundations.md), phase E |
| Speaker identity | Podcast and interview edits | No |
| On-screen text (OCR) | Tutorials, slides, screen recordings | No |
| Shot quality (blurry, shaky, dark) | Skipping bad footage | No |
| Sound events (laughter, applause) | Finding reactions and highlights | No |

Plan 12 (D13) puts all of plan 10 after desktop v1, so beats, loudness and motion are not part of v1.

**New signals should be searchable, not added to the prompt.** The footage log already overflows on long videos (long-videos.md, C3).

## 5. Recommendations

In build order:

1. **Search the whole library.** One `search_footage` tool over speech and captions, covering files on and off the timeline. This is the same tool as in long-videos.md §5, so design it once. Library results need **source** times with an `asset_id`, while the agent otherwise sees only timeline times. Plan 10 (O5) already accepts this exception for `find_highlights`; use the same shape. *(P1)*
2. **Review the result before finishing,** in two stages. *(P2)*
   - **Checks without vision:** cuts that land inside a word, very short leftover clips, unintended gaps, text running past the end. These can be pure functions over the document and index.
   - **Visual review:** frames of the edited timeline with overlays, especially around cuts. This is 07 G25's tool; on the desktop it would use the export draw path (plan 12, D6) instead of the renderer service. This needs an agent model that accepts images, or a separate vision model that reports back in text.
3. **Detect retakes and false starts.** Compare nearby sentences in the transcript to find repeated lines, and offer the groups to the agent. Start with text similarity; judging the best delivery can come later. *(P3)*
4. **Build beats, loudness and motion** as designed in plan 10.
5. **Add a short project brief:** audience, target length, style and pacing, reused in every request. Small enough to do at any point. *(P4)*
6. **Add further signals when a use case needs them.** Speaker identity (interviews) and on-screen text (tutorials) look the most useful.

**Costs:** review adds model calls to every request, within today's limits of 16 calls and 300 s. New analyzers add indexing time, which is already a problem for long videos. Any prompt or tool change means re-running both agent evaluations.

### 5.1 Recommended model setup: a light watcher and a strong editor

Use two models with different jobs. **Today's design is already split this way,** with `gemma4-12b` writing captions and `qwen3-small` editing. Two parts are missing: a strong editor, and a way for it to ask the watcher questions.

| Role | Job | Volume | Model |
|---|---|---|---|
| **Watcher** | Captions footage and answers questions about specific frames | High: at least 1 440 images to caption a full hour | Light and cheap; possibly small enough to run on the user's Mac (untested) |
| **Editor** | Understands the request, searches the index, plans and makes the edits | Low: at most 16 calls per request today | The strongest affordable model with reliable tool calling |

**Why the split alone is not enough.** The editor knows only what the watcher wrote down:

- Captions are written before anyone asks a question, so they are generic. "Find where I look confused" is specific.
- The editor trusts the watcher's mistakes.
- A caption covers up to 10 s, while a good cut must be accurate to a few frames.

**The fix: let the editor ask.** Add a perception tool such as `ask_about_frames(start_ms, end_ms, question)`. The watcher looks at frames from that range and answers in text. The editor therefore needs no vision of its own.

1. The watcher captions everything once, coarsely.
2. The editor searches captions and transcript, then plans the edit.
3. The editor asks the watcher about specific moments.
4. If the editor model accepts images, it looks at a few frames itself (`view_frames`) when precision matters.

The same tool can support the visual review in item 2, provided it can also read frames of the **edited** timeline (07 G25), not just the source.

**Design points for the spec:**

- Limit questions per request, as `agent_max_view_calls` does for `view_frames`. Each one adds a remote call and waiting time within the 300 s timeout.
- Return the times of the frames examined, and let the watcher answer "can't tell", so the editor can judge how far to trust it.
- Support clips that are not on the timeline, with the same `asset_id` and source-time shape as item 1.
- A strong editor costs more per call, so compact edit results matter more (long-videos.md, C4).

**Limits:** a stronger editor does not replace library search (P1) or better signals (§4). It cannot use information that never reaches it.

**Test the editor first.** Run both existing agent evaluations with a much stronger model before building anything. `LLM_AGENT_MODEL` selects the model, but both roles share one `NRP_BASE_URL` and key, so an editor from another provider needs separate settings.

## 6. What to settle

- [x] **After parity** (14-a). Decide whether library search (P1) and the checks without vision (P2) belong in desktop v1 or come after parity. **Recommendation:** straight after parity, so the C++ agent can first be compared with the Python one.
- [ ] Settle plan 10's open item O8 ("look at my result"): this critique argues for doing it sooner than "later".
- [x] **Not now:** the app stays independent of the model, and what exists is kept (14-c). Accept or change the watcher and editor setup (§5.1), including whether visual review goes through the watcher or an editor with vision.
- [ ] Run both agent evaluations with a much stronger editor model, and compare quality, time and cost with `qwen3-small`.
- [ ] Choose the provider for the editor model.
- [x] **After every run that edited something,** for the checks without vision (14-b). Decide whether review runs on every request or only after larger edits.
- [ ] Decide where the project brief is stored. Adding it to the document needs a default that keeps today's behavior (07 G17).
- [ ] Add evaluation cases: choosing B-roll from the library, removing a retake, and catching a cut inside a word.
