# Decisions

A log of design and process decisions with the reasoning behind them. Append new entries; never rewrite old ones (except to mark one `Superseded by NNN`). The specs in `plans/` hold the full designs; this file explains **why** each choice was made. Decisions before 2026-12-01 live in the specs' decision tables and in [plans/open-decisions.md](https://github.com/profess/video-editing/blob/web-final/plans/open-decisions.md).

---

## 001. Fully implemented specs move to `plans/completed/`
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** Once a spec is fully implemented and its results are recorded, it moves to `plans/completed/` under the same name, and every link to it is updated in the same change.

**Context:** `plans/` mixed finished sprint specs (01–05, 07-0, 07-a1) with active work, so it was hard to see what is still open. Specs are "kept forever" (root AGENTS.md), so deleting them was not an option.

**Options considered:**
- Move finished specs to `plans/completed/`: chosen; `plans/` shows only open work.
- Keep everything flat and mark status in each file: status lines exist but you have to open every file.
- A status index file: one more thing to keep in sync.

**Why:** The user asked for it; it makes "what's left" visible at a glance while keeping every spec.

**Accepted downsides:** Every move breaks relative links, so each move must rewrite them (done by script, checked by a link scan).

**Concerns raised:** None.

**Revisit if:** Plans are referenced from outside the repo (external links would break on each move).

---

## 002. Scope of the "implement the open plans" goal
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** Implement spec 06, then plan 07 phase A (A2–A5), plus BUG-001; phases B–E stay future plans.

**Context:** Only spec 06 was ready. Phase A had no specs; phases B–E are each as large as all of phase A. The project workflow requires spec → goldfish test → implementation for each step.

**Options considered:**
- 06 + phase A + BUG-001: chosen.
- 06 only: leaves the foundation every later feature needs undone.
- Everything (06 + A–E): ten or more specs; too large to plan well before A exists.
- 06 + A2 only: a checkpoint, but stops short of a usable multi-track editor.

**Why:** 06 fixes a live bug; phase A ends with something usable (B-roll and music tracks, export = preview) and unblocks the rest; BUG-001 is small and user-visible.

**Accepted downsides:** Properties, keyframes, effects and new analysis layers wait.

**Concerns raised:** None.

**Revisit if:** Phase A lands and B–E become the bottleneck.

---

## 003. Working rules for the goal
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** For each unspecced step: write the spec, goldfish-test it in a fresh session, then ask the user only the real decisions (with recommendations) before implementing. Real-model evals may be run. Work on branch `open-plans` with one commit per finished step, no push unless asked.

**Context:** The user set the goal "implement all the open plans, but first ask me if there's anything unclear".

**Options considered:**
- Ask per spec: chosen; keeps the user in control of design without stalling on details.
- Use recommendations without asking (marked *rec.*): faster, but the user loses the chance to steer.
- Skip goldfish tests: faster, but A2 and A3's goldfish tests each found blockers that would have broken the build.

**Why:** The goldfish tests consistently find real holes (A3: 4 blockers, A2: 5); asking per spec keeps decisions with the owner.

**Accepted downsides:** More round trips; evals cost NRP calls.

**Concerns raised:** None.

**Revisit if:** Specs become routine (registry-shaped work in phases B/D), where fewer decisions are open.

---

## 004. Build A3 (proxies, intermediates) before A2 (renderer)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** Build order A3 → A2 → plan 08 → A4 → A5, instead of the planned A2 then A3.

**Context:** The A2 renderer reads intermediates (browser-decodable copies), and originals are never decoded in a browser (G8). In the planned order A2 would have no real input.

**Options considered:**
- A3 first: chosen; the renderer reads real intermediates from day one.
- A2 first with a stopgap that transcodes inside the export job: throwaway code.
- Merge A2 and A3: one very large step.

**Why:** No temporary code, and each step stays testable on its own.

**Accepted downsides:** The renderer (the riskiest part) starts later.

**Concerns raised:** None.

**Revisit if:** —

---

## 005. Accepted upload formats get their own spec, after A2
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** Making accepted formats clear to users (drop-zone text, picker filter, pre-upload checks, specific rejection reasons, rules served by `/capabilities`) is plan 08, built right after A2.

**Context:** The user asked how to make accepted formats clear. A2 adds audio-only uploads and `/capabilities`; A3 makes every accepted format previewable. Before those land, the messages would be wrong.

**Options considered:**
- Own spec after A2: chosen; messages are accurate the first time.
- Own spec now: messages about audio files and preview would change twice.
- Fold into A3: mixes upload UX into a media-pipeline step.
- Plan only: leaves users guessing.

**Why:** Build it once, on top of the pieces it describes.

**Accepted downsides:** Users keep the vague messages until after A2.

**Concerns raised:** None.

**Revisit if:** Users hit format confusion before A2 ships.

---

## 006. Agent vision is an explicit setting, off by default (plan 06 F-a, F-b)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** `LLM_AGENT_VISION` (default `false`) decides whether the agent gets frames and `view_frames`. Without vision, visual requests use the SHOT captions and the agent states its assumption.

**Context:** The production model `qwen3-small` is text-only, but `view_frames` was offered to it; any call failed the whole request with an LLM error.

**Options considered:**
- Explicit setting: chosen.
- Infer from the model name: names and NRP aliases change without notice.
- Probe the model at startup: a network call and a flaky signal.

**Why:** Configuration next to `LLM_AGENT_MODEL` is explicit and testable; it fixes the live bug by construction (no image can be produced).

**Accepted downsides:** Visual precision (F5) needs a vision model; switching models means setting two variables.

**Concerns raised:** None.

**Revisit if:** NRP exposes model capabilities in its API.

---

## 007. Silences cut from SILENCE ranges; fillers from a dedicated tool (plan 06 F-c, F-d, F-g, F-h)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** A prompt rule plus `get_silences` for silences; `find_fillers` for fillers, which removes **all** fillers when the user names some ("ums and uhs"), matching spellings after collapsing repeated letters ("Ummm" → "um").

**Context:** Eval F1 and F2 were 0/5: the agent cut gaps between SAID lines (Whisper timings around pauses are off by about 400 ms), and Whisper spelled "uh" as "Ah".

**Options considered:**
- Silences: SILENCE layer (chosen) vs padding SAID timings (treats the symptom).
- Fillers: one tool (chosen) vs a prompt list of spellings (small models skip spellings or call search many times) vs a classifier (overkill).
- Scope: all fillers (chosen) vs only the named ones (misses "Ah", the exact F2 failure).
- Matching: list + collapse repeats (chosen) vs fixed list (misses "Ummm") vs regex (harder to read and test).

**Why:** Deterministic tools beat prompt cleverness for small models; F1–F3 went to 5/5 with and without vision.

**Accepted downsides:** "Ah" used as a real word is removed; hyphenated forms ("uh-huh") aren't matched.

**Concerns raised:** None.

**Revisit if:** Users complain about real words being cut.

---

## 008. Whisper keeps fillers via a disfluent initial prompt (plan 06 F-e, F-f)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** Whisper gets `initial_prompt="Umm, let me think, uh, like, hmm... okay, so, er, here's what I mean."`; transcript `VERSION` 2; old assets are re-analyzed manually. The prompt file `system_v2.md` is edited in place.

**Context:** Whisper drops or respells fillers, so even a good tool finds nothing.

**Options considered:**
- Disfluent initial prompt: chosen; a known technique, no new model.
- Word-confidence or a filler classifier: overkill.
- Automatic re-analysis on version bump: rejected earlier (open decision B7).

**Why:** Cheap and effective; editing the unreleased prompt in place avoids a third prompt file.

**Accepted downsides:** Possible hallucinated prompt text on silent audio; older eval reports refer to an older prompt text (git history keeps it).

**Concerns raised:** None.

**Revisit if:** Hallucinations show up in real transcripts.

---

## 009. Eval misses: iterate on the prompt, then ship (plan 06 F-i)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** If a gated eval case misses 4/5, change only the prompt wording for at most 3 rounds, recording each run; then record a known gap and ship. The vision gate and green tests are hard gates.

**Context:** Evals are nondeterministic and cost money; the vision gate fixes a live bug regardless.

**Options considered:**
- Iterate then ship: chosen.
- Block the merge until every eval passes: could hold back the live-bug fix indefinitely.

**Why:** Bounds the effort while never shipping the bug. (In the end no iteration was needed: all gated cases passed 5/5.)

**Accepted downsides:** A shipped spec could carry a known gap.

**Concerns raised:** None.

**Revisit if:** A gap ships and users hit it.

---

## 010. Derived media: separate table and job kind, startup backfill (A3-a, A3-b, A3-c)
**Date:** 2026-12-01
**Status:** Accepted; "version bumps do not rebuild" superseded by 025

**Decision:** Proxy and intermediate status live in a new `asset_media` table, are made by a new `media` job kind (concurrency 1, started as its own task next to the analyze job), and existing assets are backfilled automatically at startup. Version bumps do not rebuild.

**Context:** Every asset, old and new, needs both layers; the footage index already has a similar per-layer table.

**Options considered:**
- New table (chosen) vs new rows in `asset_analyses`: every index reader would have to filter them out.
- Own job kind (chosen) vs inside the analyze job: the index would wait behind minutes of transcoding.
- Startup backfill (chosen) vs a script someone must remember to run.

**Why:** Clear separation of consumers, parallel work, and zero user action for existing assets (verified on the live app).

**Accepted downsides:** One more table and job kind; a big library queues many jobs at startup.

**Concerns raised:** None.

**Revisit if:** Libraries grow large enough that startup backfill floods the queue.

---

## 011. Intermediate and proxy encodings (A3-d, A3-e, A3-h)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** Intermediate: H.264 High CRF 12, no B-frames, 1 s GOP, constant frame rate at the source rate starting at source time 0, plus a 16-bit WAV aligned to source time 0. Rates above 120 fps become 60 fps. Proxy: shorter side 540 px (no upscale), 0.5 s GOP, AAC 128k.

**Context:** The renderer needs frame-exact lookup; the preview needs fast seeking; some files report absurd rates (90000 fps).

**Options considered:**
- CFR intermediate (chosen) vs keeping VFR: VFR footage has no frame within half a frame at some times.
- VP9/AV1: same correctness, 4–20× slower to encode (phase 0).
- Absurd rates: cap at 60 (chosen) vs fail the layer (blocks exports) vs keep (enormous files).

**Why:** Matches phase 0's proven combination, adds alignment guarantees the renderer depends on, and handles odd files without failing.

**Accepted downsides:** Large intermediates (measured in A3's results); slow-motion above 120 fps loses frames; HDR is treated as BT.709.

**Concerns raised:** None.

**Revisit if:** Storage becomes a problem (intermediates can be evicted and rebuilt) or HDR footage matters.

---

## 012. The preview switches to proxies now (A3-f)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** The existing preview plays an asset's proxy once it's ready (picked when a clip loads, no mid-clip reload; "unavailable" tracked per URL), closing open decision D1.

**Context:** HEVC/ProRes/MKV showed "Preview unavailable"; A4 will rewrite the preview later.

**Options considered:**
- Switch now, simple version: chosen.
- Wait for A4: users keep the broken preview meanwhile.

**Why:** A small change with an immediate user-visible fix; A4 keeps the proxy concept.

**Accepted downsides:** A proxy that becomes ready mid-clip is picked up only at the next clip load.

**Concerns raised:** None.

**Revisit if:** —

---

## 013. Free-space guard for derived media (A3-g)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** A proxy or intermediate is not attempted with less than 5 GiB free (`MEDIA_MIN_FREE_BYTES`).

**Context:** Phase 0 filled the disk and took Docker Desktop down; CRF 12 intermediates are large.

**Options considered:**
- Guard before each layer: chosen.
- No guard: risks a full disk again.

**Why:** Cheap insurance against a failure that is painful to recover from.

**Accepted downsides:** Layers fail on small disks until space is freed.

**Concerns raised:** None.

**Revisit if:** Storage moves to S3 (free space is no longer local).

---

## 014. Audio tracks and audio-only uploads in A2 (A2-a, A2-b)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** A2 adds an `audio` track kind (HTTP only until A5) and accepts audio-only uploads (MP3, WAV, M4A) in the backend.

**Context:** A2's done-criteria include an audio-track case; music and voice-over need audio files, and uploads currently require video.

**Options considered:**
- Both in A2: chosen.
- Audio tracks only from video files' sound: makes audio tracks nearly useless.
- Defer audio-only uploads to plan 08: plan 08 is about messaging, not backend support.

**Why:** Audio tracks without audio files aren't usable; the backend support belongs with the tracks.

**Accepted downsides:** A2 grows (probe, media layers, analysis and operations all learn about audio-only assets); the UI can't place them until A5.

**Concerns raised:** None.

**Revisit if:** —

---

## 015. Upper-track letterbox bars are transparent (A2-c)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** When an upper video clip doesn't fill the frame, the bars beside it show the track below.

**Context:** First multi-track compositing.

**Options considered:**
- Transparent: chosen; how Premiere and Resolve behave.
- Black: hides the track below for no reason.

**Why:** Expected NLE behavior; enables picture-in-picture-like layouts for free.

**Accepted downsides:** None significant.

**Concerns raised:** None.

**Revisit if:** —

---

## 016. Exports fail fast when intermediates aren't ready (A2-d)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** A compositor export whose files' intermediates aren't ready fails at once with "N files are still being prepared; try again in a moment".

**Context:** Intermediates take seconds to minutes after upload.

**Options considered:**
- Fail fast: chosen.
- Wait up to 10 minutes inside the job: a job that silently sits is worse than a clear message.

**Why:** Clear, simple, and the wait is usually short.

**Accepted downsides:** The user may need to click Export twice right after uploading.

**Concerns raised:** None.

**Revisit if:** Users frequently export right after upload.

---

## 017. The renderer proxies media to its page (A2-e)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** The render page in headless Chrome fetches media only from the renderer's own server, which streams it from the backend's endpoints.

**Context:** A browser page served by the renderer can't fetch backend URLs (cross-origin); the goldfish test found every fetch would fail.

**Options considered:**
- Renderer proxy: chosen; no backend change, no browser security flags.
- CORS on the backend for the renderer origin: opens CORS on the API.
- Disable web security in Chromium: a bad habit even internally.

**Why:** Keeps the backend API closed and the storage interface intact (media still goes through backend endpoints).

**Accepted downsides:** One extra hop for media bytes.

**Concerns raised:** None.

**Revisit if:** Media moves to S3 with presigned URLs (the page could fetch them directly with proper CORS on the bucket).

---

## 018. A clip's first frame is exactly its in point (A2 frame rule)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** The compositor maps output frames to source frames relative to the clip's first output frame (as the FFmpeg exporter does), not by exact clock time.

**Context:** When a clip starts between two frames, the two rules pick source frames up to half a frame apart; the case tables and the A4 preview inherit the choice.

**Options considered:**
- Segment-relative (in point first): chosen; frame-for-frame parity with old exports.
- Exact clock time: mathematically uniform, but differs from old exports.

**Why:** Parity is A2's acceptance test, and editors expect a cut to start on its in point.

**Accepted downsides:** Up to half a frame of drift versus true time on clips starting off-grid.

**Concerns raised:** None.

**Revisit if:** Variable speed or keyframes need a continuous time map (phase B/C).

---

## 019. Text layout follows the export (A2 text)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** Text sits at its position and a background box grows 12 px around it; line breaks make multiple lines (as `drawtext`). The preview is aligned with this in A4.

**Context:** The FFmpeg export and the editor preview disagree slightly on background boxes.

**Options considered:**
- Match the export: chosen.
- Match the preview: would change how existing exports look.

**Why:** The export is what users ship; the preview moves onto the compositor in A4 anyway.

**Accepted downsides:** The current preview stays slightly off until A4.

**Concerns raised:** None.

**Revisit if:** Text styling grows (fonts, alignment) in phase B/D.

---

## 020. Renderer loads whole files, with a 10-minute cap (A2 memory)
**Date:** 2026-12-01
**Status:** Accepted

**Decision:** In A2 the render page loads each intermediate and WAV whole, and compositor exports over 10 minutes are refused (the FFmpeg exporter still handles them). Streaming with range requests is added before A5 makes the compositor the default.

**Context:** Whole-file loading uses several GB for long 4K projects; streaming is more work.

**Options considered:**
- Whole files + cap: chosen; the thinnest slice that proves the path.
- Stream from the start: no cap, but A2 takes longer.

**Why:** A2's goal is a proven end-to-end path; the cap is harmless while the FFmpeg exporter remains the default.

**Accepted downsides:** A known limit to remove before A5; extra work later.

**Concerns raised:** None.

**Revisit if:** A5 is next (streaming becomes mandatory then).

---

## 021. Test clips are tagged BT.709; untagged sources stay ambiguous (A2 parity)
**Date:** 2026-12-04
**Status:** Accepted (confirmed by the user 2026-12-04)

**Decision:** The generated test clips (`tests/support/media.py:make_clip`) are encoded with the BT.709 matrix and tagged BT.709, and `sample_rgb` honours that tag. The renderer and the intermediates are unchanged: tagged sources keep their tags through the intermediate, and Chromium reads them correctly.

**Context:** The first parity run differed by 19-24 levels per channel on every clip. The lavfi clips were HD, untagged, with BT.601 numbers (FFmpeg's default). FFmpeg reads untagged video as BT.601; Chromium reads it as BT.709. The compositor output was correct for a BT.709 reading (and tagged so); FFmpeg's export passed the source numbers through untagged. A tag-honouring player shows both exports the same, so neither renderer was wrong; the fixtures were ambiguous.

**Options considered:**
- Tag the test clips (BT.709, like camera and phone footage): chosen.
- Convert or tag every intermediate as BT.601 when the source is untagged: matches FFmpeg's reading, but contradicts what browsers (and the proxy preview) show for HD, and swscale can't convert the matrix of YUV→YUV without another filter.
- Loosen the parity tolerance: hides a real class of colour bugs.

**Why:** Real footage is tagged; the test should check the renderer, not an ambiguity of FFmpeg's test sources. Measuring a file the way a player shows it (honouring the tag) is the honest comparison.

**Accepted downsides:** Untagged SD sources may look slightly different in compositor exports than in FFmpeg exports (Chromium assumes BT.709). Not handled in A2.

**Concerns raised:** None yet.

**Revisit if:** Users upload untagged footage whose colours shift in compositor exports. The fix then is to tag the intermediate from the source's probed (or guessed by size) colour space.

---

## 022. Parity colour tolerance is 16, not 12 (Chromium's BT.709 blue)
**Date:** 2026-12-04
**Status:** Accepted (confirmed by the user 2026-12-04)

**Decision:** The parity test compares the compositor and FFmpeg exports with a mean-colour tolerance of **16** per channel (spec §4.4 said 12). Spec 07-a2 §4.4 is updated.

**Context:** With correctly tagged clips, every compared crop matched within 2 levels except fully saturated blue: (0, 1, 239) in the compositor vs (0, 0, 252) in FFmpeg, a difference of 13. In isolation (renderer image, 2026-12-04): Chromium turns the BT.709 TV-range blue (Y 31, Cb 239, Cr 117) into RGB (0, 0, 239) whether the frame is drawn to a canvas, made into an `ImageBitmap`, or copied with `VideoFrame.copyTo({format: "RGBA"})`, and with or without `--disable-gpu` / `--force-color-profile=srgb`. Chromium's own WebCodecs round trip is exact. This matches libyuv's BT.709 table, whose blue coefficient is clamped to 2.0 (instead of 2.112) so it fits its 8-bit SIMD arithmetic: B is short by 0.112 × (Cb − 128), at most 12.5 levels for pure blue. Red and green are exact.

**Options considered:**
- Tolerance 16 (12.5 worst case plus encoder rounding): chosen.
- Keep 12 and leave R1 failing: it would flag a platform limit, not a renderer bug.
- Convert YUV→RGB ourselves (WebGL shader on `copyTo` planes): exact, but a new draw path for the export (and later the preview); too big for A2.

**Why:** The threshold exists to catch wrong frames, positions, matrices and ranges. Those show up as differences of 20 or more (DECISIONS 021's mismatch was 19-24). A 16 tolerance still catches them and accepts the measured platform limit.

**Accepted downsides:** Saturated blues in compositor exports are up to about 5 % darker than in FFmpeg exports.

**Concerns raised:** None yet.

**Revisit if:** Users notice blue shifts, or A4's preview needs exact colour. The fix is a WebGL YUV→RGB step in `FrameSource`.

---

## 023. The preview proxy follows the intermediate's alignment contract (A40-a)
**Date:** 2026-12-04
**Status:** Accepted (confirmed by the user 2026-12-04)

**Decision:** Proxy v2 is encoded at the intermediate's constant rate from source time 0 (`fps=N/D:start_time=0`, `-fps_mode cfr`) with no B-frames (`-bf 0`), at preview size (shorter side ≤ 540, `veryfast`, CRF 23, Main, 0.5 s GOP, AAC). Proxy frame `i` and intermediate frame `i` show the same source instant. The proxy's audio is aligned too (`aresample=async=1:first_pts=0`, the WAV's rule; user, 2026-12-04): audio that starts late in the source is padded with silence, so the preview, which plays sound from the proxy (A4 D14), stays in sync with the picture and the export.

**Context:** The A4 preview decodes the proxy with WebCodecs when paused or scrubbing so the shown frame is exact. The v1 proxy kept the source's own (possibly variable) timing and B-frames, so the A2 page reader, which assumes the intermediate's contract, could not address "frame `n`" in it.

**Options considered:**
- Align the proxy with the intermediate: chosen; the A2 reader works on proxies unchanged.
- A reader that handles B-frames, edit lists and variable timing: more decoder logic in two hosts, and frame numbers would still differ from the intermediate's.
- Paused frames by seeking a `<video>`: the browser picks the frame; "exact" can't be guaranteed or tested.

**Why:** One frame numbering for preview and export, one reader, testable equality (media test P1 at 30, 29.97, variable and 240 fps).

**Accepted downsides:** Proxies of variable-rate sources duplicate or drop frames like the intermediate does; no B-frames makes proxies somewhat larger (measured in plans/results/07-a4-0).

**Concerns raised:** The implementation found that v2 at first aligned only the video, leaving late-starting audio offset in the preview; fixed by the audio rule above.

**Revisit if:** The intermediate's contract changes (the proxy must follow), or proxy size becomes a problem.

---

## 024. The editor gets asset facts from the proxy, sized like the intermediate (A40-b)
**Date:** 2026-12-04
**Status:** Accepted (confirmed by the user 2026-12-04)

**Decision:** `AssetOut.preview_facts` carries the compositor's `AssetFacts` (`rate_num`, `rate_den`, `frame_count`, `width`, `height`, `has_video`, `has_audio`) once a v2 proxy is ready, else null. Rate and frame count come from the proxy; `width`/`height` are the intermediate's (display size rounded down to even), computed from the asset row; audio-only assets get zeros with `has_audio: true`.

**Context:** `sceneAt` and `audioPlan` need these facts. The export reads them from the intermediate, which can be ready many minutes after the proxy (about 19 min for 60 s of 4K60).

**Options considered:**
- From the v2 proxy, intermediate size: chosen; ready as soon as the preview is.
- From the intermediate: blocks the preview for minutes on large uploads.
- Estimated from `fps` and `duration_ms`: wrong for 29.97 fps (rounded float) and variable-rate sources.

**Why:** Preview layout equals export layout exactly (same rectangle; `draw` scales the 540p image into it), and the facts equal what the renderer receives (media test P2).

**Accepted downsides:** The size is computed, not measured from the intermediate; it relies on the intermediate keeping its `trunc(iw/2)*2` rule.

**Concerns raised:** None.

**Revisit if:** The intermediate's size rule changes, or a layer is ever scaled differently.

---

## 025. Outdated derived media is rebuilt at startup (A40-c)
**Date:** 2026-12-04
**Status:** Accepted (confirmed by the user 2026-12-04); supersedes the "version bumps do not rebuild" part of 010

**Decision:** The startup backfill also queues every layer that is `ready` with `version < VERSIONS[layer]` (`layer_outdated`). Failed layers are still left alone.

**Context:** Proxy v2 is needed for preview facts and exact frames; with A3-c every existing asset would keep its v1 proxy until it was re-uploaded or rebuilt by hand.

**Options considered:**
- Rebuild outdated layers at startup: chosen; zero user action, like the original backfill.
- Keep A3-c: every existing project lacks preview facts until each asset is rebuilt by hand.

**Why:** Proxies build at about 5× real time, so rebuilding a POC library is cheap; the backfill already runs once per startup and is idempotent.

**Accepted downsides:** An `INTERMEDIATE_VERSION` bump now rebuilds every intermediate (slow for 4K), so it must be bumped only deliberately. While a proxy rebuilds, its status is `pending`: the preview falls back to the original and `preview_facts` is null.

**Concerns raised:** None.

**Revisit if:** Libraries grow large enough that rebuilds at startup flood the media queue, or an intermediate recipe change is needed.

---

## 026. Use ranged reads for preview proxies and whole-file reads for export

**Date:** 2026-12-04

**Status:** Accepted

Preview range requests fetch a bounded startup prefix and then request complete GOP windows. The prefix can include media bytes for small files. The export renderer shares the reader and retains whole-file requests until A5. A bounded prefix avoids eagerly downloading large previews while permitting reuse of the same MP4 sample parser.

## 027. Keep playback on one audio clock and one frame boundary

**Date:** 2026-12-04

**Status:** Accepted

Clock time selects one snapped output frame for picture, pool activity, and gain. Pause active slots and mute master audio while the clock is held. New proxies can join at their current source offset without interrupting ready layers. Publish paused and live pictures through one staged canvas queue so an obsolete scrub cannot overwrite the display.

## 028. Ship the same DejaVu Sans font in both hosts

**Date:** 2026-12-04

**Status:** Accepted

Both hosts use the packaged renderer font. Preview video continues while the font is loading or if it fails, and text is omitted with an explicit status on failure. This keeps fallback lettering out of parity comparisons.

## 029. Filter unavailable assets in the preview host

**Date:** 2026-12-04

**Status:** Accepted

Filter unavailable clips from scene, audio, and pool planning while preserving the original timeline end. This leaves lower layers visible and lets the editor report the unavailable asset beside the canvas. The strict export compositor keeps its own validation.

---

Entries 030–041 are plan 09 (agent plan mode, [plans/09-agent-plan-mode.md](https://github.com/profess/video-editing/blob/web-final/plans/completed/09-agent-plan-mode.md)) decisions P9-a to P9-l. The spec's §6 recommendations were treated as accepted at the user's request on 2026-12-05 when the plan was implemented.

## 030. Plan mode is a dry run of the real agent, reviewed as a result (P9-a)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** In Plan mode the agent runs exactly as in Normal mode on an in-memory copy, and the job stores the operations and the before/after documents instead of saving. The user reviews (and plays) the result, then applies it; Apply replays the recorded operations with their recorded ids.

**Context:** Large or interpretive requests ("cut all the silences") needed an apply-scrub-undo round trip to inspect, and a manual edit during a run lost all agent work (open decision D3).

**Options considered:** plan-then-execute (Claude Code / Cursor style, a second model run executes a prose plan); step-gated approval per tool call (LangGraph `interrupt`); keep apply-immediately; per-edit accept/reject; a hidden project branch.

**Why:** The agent's edits are already side-effect free until saved, so a dry run costs nothing extra, and the user approves the actual edit (which they can hear) rather than a promise of one. Replaying recorded ids makes the saved document equal to the reviewed one.

**Accepted downsides:** Each proposal stores two full documents (capped at 1 MiB, `proposal_too_large`); the user still gets a numbered plan only as text.

**Concerns raised:** None.

**Revisit if:** Multi-step requests appear for which a written plan before execution helps (open point O3).

---

## 031. Normal stays the default; Plan is remembered per browser (P9-b)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** `AgentRequest.mode` defaults to `"apply"` (Normal). The panel's chosen mode is kept in `localStorage` (`agentMode`: `normal` / `plan`; anything else reads as Normal).

**Context:** Existing clients, evals and the e2e test send no mode.

**Options considered:** Plan by default; per-project setting; per-browser setting.

**Why:** Backward compatible, and small edits stay one step. Users who prefer review switch once.

**Accepted downsides:** The setting does not follow the user across browsers.

**Concerns raised:** None.

**Revisit if:** Users mostly work in Plan mode, or auto-propose for large edits (O2) is wanted.

---

## 032. Proposals live in the agent job's result; no new table (P9-c)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** The proposal (operations with `created_ids`, both documents, `format`, `base_version`) is part of `jobs.result`; Apply writes `applied_version` into the same JSON.

**Options considered:** a `proposals` table; the job result.

**Why:** A proposal is the output of one job and has the job's lifetime; no migration, and `GET /jobs/{id}` already polls it.

**Accepted downsides:** Job lists carry proposal documents (O4); review state is derived on the client.

**Concerns raised:** None.

**Revisit if:** Job storage grows measurably or proposals need their own lifecycle.

---

## 033. Stale proposals are never rebased (P9-d)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** Apply answers 409 `version_conflict` when the project changed since `base_version`; the panel marks the review Out of date and offers Re-run and Revise.

**Why:** The agent's times and ids refer to the old document; rebasing ripple edits is not safe in general.

**Accepted downsides:** Any edit, even an unrelated one, makes a proposal stale.

**Concerns raised:** None.

**Revisit if:** Users often edit unrelated parts while reviewing (O5: rebase disjoint edits).

---

## 034. Revise is a new stateless Plan job with bounded context (P9-e)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** Revise submits a new propose-mode job on the latest saved document; the prompt is built by `build_revise_prompt` from the original request, the previous reply (≤ 4000 chars) and operations (≤ 50 lines), and all feedback so far (last 5).

**Options considered:** stored conversation threads; editing the previous proposal; re-running with the feedback appended to the original prompt.

**Why:** Keeps the agent stateless (B5) with one structured follow-up; the previous operations give the model the context to change only what the feedback asks.

**Accepted downsides:** Earlier proposals in a chain are represented only by their feedback.

**Concerns raised:** None.

**Revisit if:** Revisions lose earlier feedback in practice (eval F7).

---

## 035. No partial accept in v1 (P9-f)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** A proposal is applied whole or not at all.

**Why:** Operations in a group depend on each other (ids created by splits, ripple shifts). Per-range toggles of a single `remove_ranges` would be safe and are left as O1.

**Accepted downsides:** "All but one cut" needs a Revise.

**Concerns raised:** None.

**Revisit if:** Users ask for it (O1).

---

## 036. Plan mode asks the model for a numbered plan (P9-g)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** The system prompt's `{mode_rules}` placeholder is "Begin your reply with a short numbered plan of what you did, then your assumptions." in propose mode and empty in apply mode (the apply prompt changes only by whitespace). It is filled before the data placeholders so project text cannot inject it.

**Why:** The reply sits above the changes list; a plan makes it scannable.

**Accepted downsides:** A prompt change: both evals must be re-run (pending, see the results file).

**Concerns raised:** None.

**Revisit if:** The plan text degrades tool use in the evals.

---

## 037. Shift+Tab switches modes, only in the request box (P9-h)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** Shift+Tab in the agent request box cycles Normal → Plan (as in Claude Code); a clickable Normal | Plan toggle shows the mode; an `aria-live` line announces changes.

**Why:** The user chose Shift+Tab; scoping it to the box keeps the browser's backward-focus key everywhere else (no keyboard trap: Tab still leaves the box, and the toggle does the same without the shortcut).

**Accepted downsides:** Backward focus from the request box needs a click or Tab to the toggle.

**Concerns raised:** None.

**Revisit if:** More modes are added (the cycle is over an ordered list).

---

## 038. The Proposed view is view-only (P9-i)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** While Proposed is shown, `commit()` and `useUndoRedo` refuse (toast "Switch to Current (agent panel) to edit") and edit-only controls are disabled; timeline, preview, inspector and playback read `useDisplayedDocument()`. Apply is the one write allowed. The changes list compares the proposal's own documents by id and tags items on tracks the timeline doesn't draw (`isTrackShownOnTimeline`).

**Why:** One guard at the two write paths covers every edit route; editing a document that isn't the saved one would be meaningless.

**Accepted downsides:** The user must switch to Current to edit.

**Concerns raised:** None.

**Revisit if:** A ghost overlay of removed items is added (follow-up), or A5's multi-track timeline changes which tracks are hidden.

---

## 039. Result union and Apply's check order (P9-j)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** Agent results are `kind: "applied" | "proposal"` (proposals have no `version`); legacy results without `kind` read as applied. `POST /jobs/{id}/apply` checks, in one transaction with the job row then the project row locked: 404 `job_not_found`; already applied → 200 with the original version; 409 `proposal_unsupported`; 409 `version_conflict`; 409 `proposal_replay_failed` (rolled back); else one agent undo group plus `applied_version`. Undo is offered on a proposal only after Apply.

**Why:** Idempotent retries (check 2 before 4), no race with manual edits (row lock), and a client that can never mistake a proposal for a saved edit.

**Accepted downsides:** `JobOut` validates both documents on every poll (O4).

**Concerns raised:** None.

**Revisit if:** Proposals need partial apply or rebasing.

---

## 040. One review per editor, owned by the latest Plan submit (P9-k)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** The store holds `openReviewJobId` and `reviewOwnerJobId`; the latest Plan submit (or a Review click) owns the review, a finished owner opens it without switching the view, Discard drops ownership only for the open review and jobs launched from it. One agent job at a time via `agentJobActive`; Plan jobs don't set the timeline's `agentRunning` banner. Reload doesn't restore a review.

**Why:** Simple, predictable rules for overlapping requests without server-side review state.

**Accepted downsides:** Conversation turns and the open review are lost on reload (as before).

**Concerns raised:** None.

**Revisit if:** Conversation threads become persistent.

---

## 041. Revise contract (P9-l)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** `revise: {previous_job_id}` on a propose request, feedback in `prompt`; eligibility (succeeded, unapplied, non-null, supported-format proposal in the same project) is checked at submit (422 `revise_not_allowed`); the job stores `root_prompt`, `feedback_history` (last 5) and `previous_job_id`, so Re-run of a revision keeps all feedback. The inline feedback field lives on the review card.

**Why:** Errors at submit instead of failed jobs; Re-run is a plain resubmit.

**Accepted downsides:** A proposal applied from another tab after submit is still revised (the stale note covers it); every `revise_not_allowed` shows the same message.

**Concerns raised:** None.

**Revisit if:** The 5-feedback window proves too short.

## 042. A proxy rebuilt with identical facts is not detected by an open preview (A4)
**Date:** 2026-12-05
**Status:** Accepted

**Decision:** The preview invalidates its proxy caches (ranged sample tables, per-clip readers, pooled elements) only when an asset's `preview_facts` or `media.proxy` status changes identity in the polled asset list (a `?preview=N` URL epoch per asset). A rebuild that keeps the same facts and starts and finishes between two polls is not detected; the preview may keep the old sample table until it remounts (reload or reopening the project). Spec 07-a4 §4.5 required invalidation on a change of facts only, so this is a documented limitation, not a gap.

**Options considered:** (1) Accept the limitation (chosen). (2) Add a proxy revision token (e.g. `media.proxy_revision` or the file's ETag) to `AssetOut` and key caches by it: correct, but a backend schema change outside A4's scope. (3) Send `If-Range` with the first response's ETag on every range request and drop the track on a 200: catches it lazily, but turns a stale cache into a failed frame plus retry logic in the shared reader.

**Why:** Proxies are rebuilt only by a version bump at startup (DECISIONS 025) or by `POST /assets/{id}/media`, which the editor UI does not call. Both set the layer to `pending` first, and while it is `pending` `preview_facts` is null, so any asset poll inside that window invalidates the caches. The gap is a rebuild whose whole `pending` window falls between polls (the editor polls assets every 2 s only while some layer is busy), which today needs an API call from outside the editor.

**Accepted downsides:** If a future feature rebuilds proxies in place (e.g. re-encode on demand) without a status transition, an open preview can decode with wrong byte offsets until reloaded.

**Concerns raised:** None.

**Revisit if:** Anything rebuilds a proxy without passing through `pending`, or the backend gains a per-layer revision; then choose option 2.

## 043. Independent track output controls (A5)

**Date:** 2026-12-05

**Decision:** Video hide and mute are independent. Audio has mute and overlay has hide. Solo is preview state and honors output flags.

**Why:** Supports hiding interview footage while retaining dialogue.

## 044. Track management (A5)

**Date:** 2026-12-05

**Decision:** Add, rename, reorder, and delete through existing edit operations. Occupied deletion requires confirmation. The last video track is protected.

**Why:** Maintains one undo group and protects valid projects.

## 045. Timeline row ordering (A5)

**Date:** 2026-12-05

**Decision:** Visual tracks show top layer first. Audio rows sit below visuals in document order.

**Why:** Matches the visible stack while keeping sound rows grouped.

## 046. Cross-track placement (A5)

**Date:** 2026-12-05

**Decision:** Make room on the destination track and preserve the source gap. Cross-row snapping uses item edges.

**Why:** The destination follows existing placement and the source remains stable.

## 047. Agent track editing (A5)

**Date:** 2026-12-05

**Decision:** Expose track tools. The agent can delete only empty tracks and perception chooses a track, defaulting to Main.

**Why:** Gives the planner enough scope for music and B-roll while keeping footage reads deterministic.

## 048. Compositor export cutover (A5)

**Date:** 2026-12-05

**Decision:** Use the renderer with ranged video and reject unavailable intermediates before creating an export job.

**Why:** One composition path and an actionable readiness response.

## 049. Atomic creation on drop (A5)

**Date:** 2026-12-05

**Decision:** Use new_track on add_clip or move_clip for drop-zone edits.

**Why:** The user gets one undo step and operations need no forward ID reference.

## 050. Retimed clips are silent until pitch handling ships (plan 10 O1)

**Date:** 2026-12-05

**Decision:** In plan 10 phase M1, a video-track clip with `speed ≠ 1` contributes no sound, and `speed ≠ 1` on audio-track clips is rejected. Pitch-preserved retimed audio (07 G21) moves to its own later plan.

**Options:** (a) build G21's pitch-preserved derived audio in M1; (b) silent retimed clips now, G21 later.

**Why:** Speed changes are mostly used for visuals, often under music, so retimed clip audio adds little at first, while derived media adds a job type, a cache and an export readiness case. (b) ships speed sooner without closing the door on G21.

**Accepted downside:** Users who slow down a clip with speech or game sound hear nothing from it, and music can't be retimed.

**Revisit:** When users need retimed clip audio or retimed music; G21's design stands and lifts both restrictions.

## 051. Highlight detection by loudness and motion, in source time (plan 10 O4, O5)

**Date:** 2026-12-05

**Decision:** `find_highlights` ranks moments in library assets by an equal-weight score of normalized loudness and frame motion, returns the nearest dense caption for the agent to judge, and returns **source ranges with `asset_id`**.

**Options:** loudness only; loudness + motion; captions in the score. Timeline time only vs source ranges.

**Why:** Footage may be silent (screen captures, muted action cams), so loudness alone fails; caption text is not a reliable number. A highlight edit picks from footage that is not on the timeline yet, so there is no timeline time to report; `place_clips` takes the same source shape, so the agent never converts.

**Accepted downside:** A second place where the agent handles source time (after the existing `trim_clip` in/out params); the prompt has to say which tool uses which time base, and models have confused the two before (`backend/app/agent/AGENTS.md`).

**Revisit:** If the agent mixes time bases in evaluations, or a game-event detector earns its weight.

## 052. Agent vision gated on evaluations (plan 10 O7)

**Date:** 2026-12-05

**Decision:** Turn on `LLM_AGENT_VISION` only if a vision-capable agent model passes both agent evaluations (4 of 5 runs per case, including plan 10 §4.6); otherwise keep vision off.

**Options:** keep vision off; turn it on unconditionally; turn it on behind the evaluation gate.

**Why:** `view_frames` lets the agent confirm a highlight ("is this a kill?"), but switching `LLM_AGENT_MODEL` can regress planning, which the current model was chosen for (2026-11-11 evaluation).

**Accepted downside:** Evaluation cost and time; highlight edits may still run without vision.

**Revisit:** When the evaluation results are in (`plans/results/`).

## 053. Demo readiness only, no new editing features (plan 11 D1)

**Date:** 2026-12-07

**Decision:** The demo uses only features that already exist (plans 01–09, A1–A5). Plan 11 adds setup and preflight scripts, a chain evaluation, a browser test and a runbook, and no operations or tools. Music is deferred to plan 10.

**Options:** a talking-head cleanup demo on existing features; add music under the talk (needs plan 10 M1 for volume); a montage demo (needs plan 10 M1–M2).

**Why:** Everything the cleanup story needs exists. What was missing was confidence that the exact sequence works repeatably with the real model. Music at full volume would drown the speech, and plan 10 M1 is large.

**Accepted downside:** The demo shows no audio work and no montage.

**Revisit:** When plan 10 M1 (volume) ships, music can be added to the script.

## 054. The chain evaluation lives in `eval_footage.py --demo` (plan 11 D2)

**Date:** 2026-12-07

**Decision:** The demo chain (C1 cleanup in Plan mode, C2 B-roll, C3 title, each on the previous result) is a `--demo` mode of `eval_footage.py`, not a new script.

**Options:** extend `eval_footage.py`; write a new chain script.

**Why:** `eval_footage.py` already loads the fixtures, caches the indexes, runs the real agent in memory and writes reports. The chain is about 200 lines on top of that.

**Accepted downside:** The script now has two modes, and `--demo` ignores the existing cases and `--vision`.

**Revisit:** If more chains appear, split the chains into their own module.

## 055. Synthetic fixtures in automated checks, real footage rehearsed by hand (plan 11 D3)

**Date:** 2026-12-07

**Decision:** R2 and R3 use the synthetic `talk.mp4` and B-roll fixtures, which have exact ground truth. The presenter's real recording is checked only by the preflight and by rehearsal.

**Options:** synthetic fixtures; the real demo footage.

**Why:** Real footage has no `truth.json`, so pass checks could not be exact. The synthetic talk has known pauses, fillers and a known phrase.

**Accepted downside:** The real recording's transcript and pauses are never evaluated automatically. A Whisper miss on the presenter's own phrase shows up only in rehearsal.

**Revisit:** If a hand-written `truth.json` for real footage becomes available.

## 056. When the chain misses its bar: prompt and description changes only, then the wording (plan 11 D4)

**Date:** 2026-12-07

**Decision:** If R2 misses its bar (⌈0.8 × N⌉ full chains), only prompt text (`agent/prompts/`) and tool or operation descriptions may change, and each change must keep `eval_agent.py` and `eval_footage.py` at their bars (both re-run and recorded). After three failed attempts, the demo prompt wording may change instead, everywhere (runbook, R3, chain), with both wordings and their pass counts recorded.

**Options:** tune prompts freely; add demo-specific tools or code; change the demo wording first.

**Why:** The demo must show the product as it is, not a demo-only path. Prompt changes can regress other requests, so the existing evaluations guard them. Changing the wording is the cheapest fix, but it hides a weakness, so it comes last.

**Accepted downside:** Each attempt costs three real-model evaluation runs.

**Revisit:** If the model changes (`LLM_AGENT_MODEL`).

## 057. Undo/Redo right after the cleanup (plan 11 D5)

**Date:** 2026-12-07

**Decision:** S3 (Undo the whole cleanup in one click, then Redo) comes right after S2.

**Options:** right after the cleanup; at the end of the demo.

**Why:** The turn's one-click Undo applies to the latest agent group. Right after the cleanup it removes the most visible change, which shows best that an agent request is one undo group.

**Accepted downside:** None found.

**Revisit:** Never, unless the script changes.

## 058. The B-roll in checks is `broll.mp4`, a copy of `event.mp4` (plan 11 D6)

**Date:** 2026-12-07

**Decision:** The automated checks use `broll.mp4`, a byte copy of the existing `event.mp4` written by `make_eval_fixtures.py assemble`. The chain reuses `event`'s cached index under the id and filename `broll`. The runbook asks the presenter to name the real B-roll file `broll.mp4` too.

**Options:** use `event.mp4` as is; copy it as `broll.mp4`; generate new footage.

**Why:** The agent finds "the B-roll" by filename in its asset list, so a file named `event.mp4` made the prompt ambiguous (goldfish review). A copy needs no new footage or truth, and reusing the index avoids a second captioning pass.

**Accepted downside:** One more 3 MB file in `data/eval/`, and a demo that depends on the file name.

**Revisit:** If the agent should find B-roll by content (captions) and not by name.

## 059. The runbook is `DEMO.md` at the repo root (plan 11 D7)

**Date:** 2026-12-07

**Decision:** The presenter's runbook is `DEMO.md` at the repo root.

**Options:** repo root; `plans/`; a README section.

**Why:** It is an operating document for a person on the day, not a design spec, and it should be easy to find.

**Accepted downside:** One more root file.

**Revisit:** When the demo is over (it can then move to `plans/completed/` with its spec, or be deleted).

## 060. The demo uses the configured agent model with vision off (plan 11 D8)

**Date:** 2026-12-07

**Decision:** R2 and the preflight use the configured `LLM_AGENT_MODEL`. The chain runs with vision off whatever `--vision` says.

**Options:** the configured model; a demo-specific model; vision on.

**Why:** The demo should show the product as configured. The sequence needs only the transcript and silences, and vision would add cost and variance (decision 052 keeps vision gated anyway).

**Accepted downside:** The demo shows no visual search.

**Revisit:** If vision passes its evaluation gate (decision 052).

## 061. The export check compares the video-stream duration (plan 11 D9)

**Date:** 2026-12-07

**Decision:** R3 compares the exported MP4's video-stream duration (ffprobe) with the timeline duration, within one frame (≤ 1000/60 ms, inclusive).

**Options:** format duration; video-stream duration; frame count.

**Why:** The format duration includes AAC padding and priming, so it runs slightly longer than the picture. The video stream is what the timeline determines.

**Accepted downside:** The audio length is only checked for existence, not duration.

**Revisit:** If audio drift at the end of exports is reported.

## 062. The chain evaluation runs at 1920×1080, 60 fps (plan 11 D10)

**Date:** 2026-12-07

**Decision:** The chain's start document uses the demo's project settings, 1920×1080 at 60 fps, not the 1280×720 at 30 fps of the existing footage cases.

**Options:** demo settings; the existing case settings.

**Why:** The agent's prompt carries the project settings and frame-based reasoning, so the evaluation should match what the presenter will run.

**Accepted downside:** The chain and the footage cases differ in settings, so their results are not directly comparable.

**Revisit:** If the demo project's settings change.

## 063. S6 is a ripple trim of the last real main-track clip (plan 11, during implementation)

**Date:** 2026-12-07

**Decision:** The manual step S6 (runbook and R3) Shift-drags the right edge of the last main-track clip longer than 1.5 s, so the trim ripples. The spec said to plainly drag the right edge of the last main-track clip.

**Options:** keep the plain trim of the literal last clip; delete the sliver first (one more step in the script); ripple-trim the last real clip; fix silence detection so no sliver is left (a product change, outside plan 11).

**Why:** After the cleanup, the last main-track clip is a ~24 ms sliver, because the trailing SILENCE ends just before the file does. It cannot be trimmed by a second, and a plain trim of an earlier clip leaves a gap and the duration unchanged. A ripple trim shortens the video visibly with one gesture.

**Accepted downside:** The presenter must hold Shift. A ripple is `ripple_blocked` if a sync-locked upper clip straddles the edit point (e.g. a B-roll that overruns the talk); R3 then fails, which is the same failure the presenter would see.

**Revisit:** When silence detection extends the final silence to the end of the file, so that no sliver is left.

## 064. Operation case tables are shared JSON files at the repo root

**Date:** 2026-12-19

**Decision:** The operation case tables (sync-lock S1-S22, make_room R1-R16, remove_ranges, every operation's validation table, the track-operation table and the audio-track rules) move from Python DSL tables into `cases/operations/*.json`. Pytest runs them through `backend/tests/support/cases.py` (`tests/unit/test_operation_cases.py`). Each case holds a compact input document (defaults omitted, `kind` kept), the asset facts by id, the operations to apply in order, and either an expected result (normalized notation per track, optional track layout, every created id in order) or an expected rejection (`op_index`, `rule`, `field`). New ids come from a counter, `n1`, `n2`, .... This is an exception to backend testing rules 1 (scenario data local to the test) and 5 (embedded DSL), for these files only; checks the format can't express stay in Python with the DSL.

**Options:** keep the DSL tables and port them by hand to each new implementation; generate the JSON from the DSL on every run; store the files under `backend/tests/`; store full expected documents instead of notation.

**Why:** A second implementation of the operations (the desktop app's C++ port) must pass exactly the same cases, and a hand port drifts. Shared files make the cases the oracle for both, as `compositor/cases/` already is for the compositor. They sit at the repo root because they belong to no single implementation. Notation keeps expectations readable and ignores fields a case doesn't care about; full documents would break on every unrelated default. The JSON was generated once from the old tables, running every case while converting and checking it against the test's own expectation.

**Accepted downside:** A case is harder to read than a DSL row, and a new operation case now means editing JSON. Created ids and rejection fields are now checked for every case, so an implementation must ask for new ids in the same order as the Python operations do.

**Revisit:** When the desktop app moves to its own repository; it takes a copy of the files.

## D-001. reflect-cpp stays, with conventions that avoid its default handling

**Date:** 2026-12-20

**Decision:** The document structs use reflect-cpp 0.27.1 (plan 12, D11). Optional fields are `rfl::DefaultVal<Description<..., T>>`; required fields are plain members, with a valid initializer where the limit rejects an empty value; `kind` is an ordinary field; string lengths use our own `Characters` limit. The build needs a recent Apple clang (tested with 21).

**Options:** `rfl::DefaultIfMissing` with plain members; the conventions above; dropping reflect-cpp for nlohmann/json and hand-written schemas.

**Why:** The check before step 2 showed that descriptions, limits and defaults do reach the generated schema, which is what D11 needed. It also showed that `DefaultIfMissing` makes every field optional and fails on structs whose empty value is invalid, that two layouts crash schema generation, and that `rfl::Size` counts bytes where Pydantic counts characters.

**Accepted downside:** Reading an optional field takes several `.value()` calls. Errors leave out list positions, so operations must build the dotted path (`ranges.0.start_ms`) themselves in step 3. Apple clang 14 can't build the project.

**Revisit:** If a reflect-cpp upgrade fixes these, or if step 3's error paths need a separate validation layer.

## D-002. Web documents are compared after loading, not as stored

**Date:** 2026-12-20

**Decision:** The round-trip test compares what C++ writes with what the Pydantic model makes of the same stored JSON. A document C++ wrote must then come back byte for byte. The committed corpus is the six current development projects plus constructed cases for what they lack.

**Options:** compare with the stored JSON; compare with the loaded form.

**Why:** Documents stored before `hidden` and `muted` were added lack those fields, and both apps fill in the defaults (07 G17), so the stored text can't come back unchanged. The 68 distinct documents in the development project history also matched, but they are not committed because their text overlays contain people's names.

**Accepted downside:** The six real projects have no audio tracks, so audio is covered only by constructed cases.

**Revisit:** When a real project with audio tracks is available.

## D-003. Operation params are checked against their generated schema, before reflect-cpp reads them

**Date:** 2026-12-20

**Decision:** Each operation's params are a C++ struct. The JSON Schema generated from it is flattened into the form the web app sends the model, and the same schema drives a small checker (`desktop/src/operations/params.cpp`). The checker names the field at fault with its dotted path and converts the values Pydantic converts (`"5"`, `5.0`, `"true"`). Only then does reflect-cpp read the struct. Rules across fields are members of the struct: `check_item` for a list item, `check` for the whole. Rejections are thrown as `OperationError`. Integers beyond 2^53 - 1 are rejected.

**Options:** reflect-cpp's own errors; a hand-written check per operation; the generic checker.

**Why:** The agent corrects itself from `rule` and `field`, and reflect-cpp's errors leave out list positions (D-001) and reject numbers a model may send as text. One checker covers every operation, and the schema the model sees can't disagree with what is enforced. The limit on integers is the largest that JSON readers carry exactly, and it keeps sums of times from overflowing.

**Accepted downside:** The checker supports only the schema features our params use; anything else throws a `logic_error`.

**Revisit:** If params need a schema feature the checker lacks, or if reflect-cpp's errors gain list positions.

## D-004. A Claude Code hook formats and lints C++ on every edit

**Date:** 2026-12-20

**Decision:** The project's `.claude/settings.json` runs `.claude/hooks/cpp-lint.sh` after each Edit or Write. For C++ under `desktop/src` and `desktop/tests` it applies clang-format in place and sends clang-tidy findings back to Claude. It follows [cpp-linter's recipe for Claude Code](https://cpp-linter.github.io/ai-coding-agents/), with the tools run through `uvx` at pinned versions (LLVM 21). The style is Google at 100 columns, which the code already nearly followed.

**Options:** cpp-linter's recipe unchanged (reports formatting, needs the tools installed); cpp-linter's pre-commit hooks; its GitHub Action; this adaptation.

**Why:** Formatting needs no judgement, so fixing it in place saves a round trip. `uvx` gives everyone the same version without an install step. The pre-commit hooks and the action check later, at commit or pull request, and can be added without changing the rules.

**Accepted downside:** About 5 seconds per edited `.cpp` file. Headers are formatted but only linted through the `.cpp` files that include them. Edits made by hand or through shell commands are not checked. The tools are downloaded on first use.

**Revisit:** When more people write C++ here (add the action), or if the delay gets in the way.

## 065. `remove_ranges` merges ranges less than one frame apart

**Date:** 2026-12-20

**Decision:** After range edges snap to clip edges, ranges closer together than one frame are merged, in the Python backend and in the desktop app. Ranges exactly one frame apart stay separate.

**Options:** merge such ranges; reject them with an error; keep the piece and allow clips shorter than a frame.

**Why:** Comparing the C++ port with Python on random edits showed that two ranges a few milliseconds apart left a clip shorter than a frame, which failed the document check, so the whole edit was refused. Nobody asks for a clip of less than one frame, and rejecting would push the problem onto the agent. The Python backend is otherwise frozen (plan 12), but a bug in the reference would be copied, so it is fixed in both, with shared cases.

**Accepted downside:** Up to one frame between two ranges is removed although it was not asked for.

**Revisit:** If the one-frame minimum for clips changes.

## D-005. The agent loop blocks its thread, and the model client uses libcurl

**Date:** 2026-12-20

**Decision:** `run_agent` is an ordinary function that returns when the run is over. It runs on a background thread with its own copy of the document. The model client uses the libcurl that comes with macOS, not `QNetworkAccessManager` as plan 12 first said.

**Options:** `QNetworkAccessManager` with an asynchronous loop on the UI thread; libcurl with a blocking loop.

**Why:** The loop reads like the Python one and can be compared with it step by step. The agent stays free of Qt, so tests and `editor-cli` run without an event loop. A blocking call on a background thread can't freeze the UI.

**Accepted downside:** The app must hand the result back to the UI thread and check that the project has not changed meanwhile. A run can't be cancelled yet, only time out.

**Revisit:** When the UI needs a Cancel button or streamed replies.

## D-006. Transcripts come from whisper.cpp with alignment times and a voice detector

**Date:** 2026-12-20

**Decision:** The transcript uses whisper.cpp with the model "small", the same first prompt as the web app, word times from its token alignment (DTW), and the Silero voice detector to leave out silences of 2 s and more.

**Options:** whisper.cpp's ordinary token times; alignment times; with or without the voice detector.

**Why:** The ordinary times were up to a second off, too much for cutting a single "um". Without the detector Whisper invents text in long silences. With both, the demo talk gives the same words as faster-whisper, most within 20 ms.

**Accepted downside:** A second model file. Alignment gives only the end of each word, so the start of a word after a pause is estimated.

**Revisit:** If real recordings give worse times than the synthetic demo talk, or if the evaluation misses its bar.

## D-007. Media times count from the start of the file

**Date:** 2026-12-20

**Decision:** Silences, shots and frames are timed from the start of the file, for sound and picture alike.

**Options:** from the start of the file; from the start of each stream, as the `ffmpeg` tool does for shots.

**Why:** In some files, mostly `.ts`, sound and picture start at different moments. With one clock for both, a cut at a silence and a cut at a shot mean the same moment.

**Accepted downside:** Shot times in such files differ from the web app's by about 20 ms.

**Revisit:** If the playback engine needs another clock.

## D-008. One command, `editor-cli`, runs the C++ agent for the existing evaluations

**Date:** 2026-12-20

**Decision:** `editor-cli agent` reads a request as JSON and prints the result; `editor-cli analyze` prints a file's footage index. The Python evaluation scripts call it with `--desktop` and keep their cases and checks.

**Options:** port the evaluations to C++; a command that the Python scripts call.

**Why:** The same cases and checks judge both versions, so their results can be compared. Nothing has to be ported twice.

**Accepted downside:** The evaluations of the desktop app need the Python environment.

**Revisit:** When the Python backend is removed.

## 066. A word's times are limited to its clip

**Date:** 2026-12-20

**Decision:** When the footage index is mapped to the timeline, the start and end of each word are limited to the clip that contains its midpoint, in the Python backend and in the desktop app.

**Options:** limit the word; drop words that cross a clip's edge; let `remove_ranges` accept negative times.

**Why:** A word that began just before the first clip got a negative timeline time, which `remove_ranges` rejects, so "remove the ums" could fail. Beyond an edge the time belonged to the neighbouring clip, so cutting the word also cut into that clip. As with 065, the reference is frozen but its bugs would be copied.

**Accepted downside:** The shown time of such a word is shorter than the spoken word.

**Revisit:** If words are ever cut in half on purpose.

## D-009. Qt 6.10.3 instead of 6.8 LTS

**Date:** 2026-12-20

**Decision:** The desktop app is built with Qt 6.10.3.

**Options:** 6.8.3, the last free 6.8 release offered by the installer; 6.10.3; 6.12.1.

**Why:** Qt 6.8.3 links Apple's AGL framework, which the current macOS SDK (26.5) no longer has. Qt 6.12.1 needs macOS 14.4, and we support macOS 13. Version 6.10.3 has neither problem. Checked by reading the files of all three, and by building and running a small Metal video window with 6.10.3 and Command Line Tools only.

**Accepted downside:** No long-term support, so fixes come only with newer versions.

**Revisit:** If stage 1 of plan 13 finds a problem, or when macOS 13 support is dropped.

## D-010. A project is one SQLite file that points to its media

**Date:** 2026-12-20

**Decision:** The project file holds the document, the media list, the undo history and the footage index. Media files stay where they are, stored by relative and absolute path. Every edit is saved at once. The code uses the SQLite that comes with macOS.

**Options:** one file or a folder; JSON or SQLite; media referenced or copied in.

**Why:** One file is easy to move and back up. SQLite writes an edit without rewriting everything and survives a crash. Copying media would double the disk use of large videos.

**Accepted downside:** Moved or renamed media must be located by hand. The same video in two projects is indexed twice.

**Revisit:** If people often lose media (add a command that collects it), or if projects are kept in cloud folders that sync while open.

## D-011. The model key comes from `.env` for now, later from the user

**Date:** 2026-12-20

**Decision:** Development builds of the app read the NRP key from the environment or the repo's `.env`. Before anyone else uses the app, users get a Settings window for their own API key, kept in the macOS Keychain.

**Options:** build the gateway first (plan 12, D4); the developer's key for now; the user's own key.

**Why:** Only the team uses the app now, so a gateway would add work without a benefit yet. With users' own keys it may never be needed.

**Accepted downside:** The app can't be given to others until Settings exist.

**Revisit:** When building Settings: decide whether the gateway is still wanted.


## D-012. Track plan lifecycle separately from review outcomes

**Date:** 2026-12-22

**Decision:** Current plans keep stable paths and record lifecycle, goldfish outcome, reviewed revision/evidence, blockers and next action in a tracking block. Each plan root has an index. Large plans track stages separately. Completed and retired plans use lifecycle folders; reviews and results use their existing purpose folders.

**Options:** Separate folders for drafts, reviewed, blocked and approved plans; metadata plus an index.

**Why:** Review, approval and implementation overlap: a reviewed plan may remain a draft, and an active master plan may contain both implemented and unreviewed stages. Stable paths avoid link churn. Review reports must identify the revision and scope; substantive changes invalidate affected readiness claims.

**Accepted downside:** Index rows must be updated alongside plan metadata. Existing completed placement is retained even where historical checks remain open; those checks are explicit. Legacy review histories without revision evidence do not become fresh passes.

**Revisit:** If manual index maintenance repeatedly drifts, generate the index from tracking blocks. Create retired directories only when they contain a retired plan.

## D-013. The choices proposed for stage 2 of plan 13 apply

**Date:** 2026-12-22

**Decision:** One project is open at a time. Deleting a project moves its file to the Trash and never touches media. Adding a file that is in the project already selects it. Project files end in `.vproj` until the app has a name.

**Options:** those in plan 13 §4.2, "Choices to confirm".

**Why:** The user asked for the whole plan to be implemented; the proposals were the plan's defaults. They were not discussed one by one.

**Accepted downside:** Changing the extension later means keeping the old one readable.

**Revisit:** When the app gets its name.

## D-014. One drawing class for preview and export, in the app's process

**Date:** 2026-12-22

**Decision:** `FrameDrawer` draws every frame with the GPU, for the window and for export. Export runs on a thread of the app and encodes with VideoToolbox at constant quality 70 and with macOS's AAC encoder.

**Options:** a separate drawing path for export (Core Image or the CPU); a helper process; a fixed bit rate.

**Why:** With one path, an exported frame can't differ from the preview; a test compares them. On the demo clips quality 70 has the similarity (SSIM) of x264 at CRF 18 and about the same size ([results](plans/results/13-stage5-export.md)).

**Accepted downside:** A crash while exporting takes the app with it. Nothing is lost, since every edit is saved. Texts can sit up to 2 px from where the web app puts them, because Qt measures them.

**Revisit:** If encoders crash in practice, or for formats beyond H.264.

## D-015. Long work is stopped by a flag that it looks at

**Date:** 2026-12-22

**Decision:** Agent runs, model requests and analyzers take a `StopFlag` (an atomic bool) and look at it between steps. Closing a project sets it and waits for the thread.

**Options:** `std::stop_token`; killing a helper process; letting threads finish on their own.

**Why:** curl, FFmpeg and whisper.cpp all offer a callback that can return "stop", so one bool reaches everywhere. Waiting for the thread means nothing can use a closed project.

**Accepted downside:** Closing a project while speech is being recognized can take up to two seconds.

**Revisit:** If that wait is noticed.

## D-016. The user downloads the speech model in the app

**Date:** 2026-12-22

**Decision:** The app offers the download of Whisper "small" and the voice detector (490 MB) from Hugging Face, checks their SHA-256 and keeps them in Application Support. Without them everything but the transcript works.

**Options:** ship them with the app; download on first start without asking.

**Why:** The app is about 180 MB; the models would more than triple it for people who don't use the agent. The checksums are built in, so a changed or damaged file is refused.

**Accepted downside:** If the files move or change there, downloads fail until the app is updated. An interrupted download starts over.

**Revisit:** When another model is chosen, or if the app gets its own server.

## D-017. Settings with the user's own key come with the agent panel

**Date:** 2026-12-22

**Decision:** The Settings window of stage 8 is built already: key, server and models. The key is kept in the Keychain. What the user sets wins over the environment. Servers must use https, except on this Mac.

**Options:** only `.env` until stage 8 (D-011).

**Why:** Both need the same class, and the panel must say what to do without a key.

**Accepted downside:** After each unsigned build macOS may ask again whether the app may read the saved key.

**Revisit:** Whether the gateway of plan 12 (D4) is still wanted is open; it is the user's decision.

## D-018. No notarization for now

**Date:** 2026-12-22

**Decision:** Notarization is removed from plan 13, and its untested steps from `scripts/package_app.sh`. The disk image is only signed ad hoc.

**Options:** notarize now; keep the untested steps in the script; remove them.

**Why:** Only the team uses the app. Notarization needs an Apple Developer account ($99 per year), and steps that nobody can run would rot.

**Accepted downside:** Macs that download the app block it until the user allows it in System Settings.

**Revisit:** Before giving the app to anyone outside the team. It then needs a Developer ID certificate, the hardened runtime with `com.apple.security.cs.allow-jit` (Qt compiles JavaScript while running), and `notarytool`.

## D-019. Subfolders in the large folders of the desktop app

**Date:** 2026-12-25

**Decision:** `agent`, `app`, `app/qml`, `engine` and `operations` in `desktop/src/` are divided into subfolders by job ([plan 16](plans/completed/16-subfolders.md)). The folders of `src/` themselves, CMake targets, namespaces and class names stay. Subfolders have no `AGENTS.md`; the parent's lists their files. The move came before both plans 15.

**Options:** leave the folders flat; group the folders of `src/` under `core/`, `media/` and `app/`; subfolders, before or after plan 15 (simplify).

**Why:** Folders with 22 to 35 files didn't show what belongs together. Only paths changed, which is a small risk, while plan 15 (simplify) is a much larger change that has had no goldfish test. One `AGENTS.md` per module keeps the description of a file in one place; the subfolders are parts of a significant directory, not significant ones themselves.

**Accepted downside:** Old plans, results and commits name the old paths. Qt's generated code needs each subfolder with a `QML_ELEMENT` class as an include path, so no subfolder may be named like a folder of `src/`.

**Revisit:** When a folder grows past about 15 files, or a subfolder needs rules of its own.

## D-020. GitHub Actions runs the desktop app's tests, and nothing else

**Date:** 2026-12-25

**Decision:** One macOS job ([plan 17](plans/completed/17-github-actions.md)) builds the preset `app` and runs every test, on `main` and in pull requests, when something the desktop app uses has changed. A red run informs; it doesn't block. Actions are pinned to commits.

**Options:** also the backend, frontend, compositor and renderer; only the tests without Qt; required checks.

**Why:** Only the desktop app is developed further. The runners are free for a public repo, and they can draw with Metal and encode video, so nothing has to be left out. Required checks would stop direct pushes to `main`, which we use.

**Accepted downside:** The web parts can break unnoticed, also when a shared case in `cases/` changes. The runner has no display, so `Window.DrawsNewPicturesWhilePlaying` is always skipped there.

**Revisit:** If the repo becomes private (macOS minutes then cost money), or if red runs on `main` are overlooked.

## D-021. A folder for the model client, and a test for the layers

**Date:** 2026-12-25

**Decision:** The client for language models moves from `desktop/src/agent/` to `desktop/src/model/`. `tests/layers_test.cpp` holds a table of which folder of `desktop/src/` may include which, and fails on any other include ([plan 15](plans/completed/15-simplify-code.md), 15-d and 15-f).

**Options:** describe the layers only in documentation, as plan 13 does; a test; a public interface per folder.

**Why:** Two wrong dependencies had got in although plan 13 describes the layers: playback and export depended on every edit operation, and the footage analyzers on the whole agent. A test catches the next one when it is made. Interfaces per folder would be more code for one app with one user of each.

**Accepted downside:** A new dependency between folders needs a change to the table as well.

**Revisit:** If the table changes so often that it no longer says anything.

## D-022. The repo holds only the Mac app, at its top

**Date:** 2026-12-25

**Decision:** The web app is removed ([plan 18](plans/completed/18-desktop-only.md)). Its last state is the git tag `web-final`. The contents of `desktop/` move to the top of the repo; its `plans/` replaces the web app's. The evaluations of the agent stay, as a small Python package in `evals/`.

**Options:** leave the web app unused, or in `legacy/`; a new repo; keep `desktop/` as a folder; keep the web app's plans; drop the evaluations or write them in C++.

**Why:** Only the Mac app is developed. Two products in one repo cost every reader time, and the root guide described the wrong one. With one product, a folder for it says nothing. A tag keeps the web app complete for free. Without the evaluations we couldn't tell whether a change makes the agent better.

**Accepted downside:** Older plans and decisions name paths that no longer exist, and the web app's plans, on which plan 10 builds, are only at the tag. Fixtures can't be exported from the web app again, so the app's behaviour is now its own reference; expected values are changed by hand only. The evaluations repeat the document's structure in Python.

**Replaces:** the place of the case files in 064, and in D-008 the evaluations' second side, the web app.

**Revisit:** If a second app, or a server, comes back.

## D-023. Two agent tools that cut by rule

**Date:** 2026-12-26

**Decision:** `cut_silences` and `cut_fillers` work out their ranges in the app and record ordinary `remove_ranges` operations ([plan 15](plans/15-long-videos.md), 15-c). This is an exception to rule 3 of the root AGENTS.md, by which a tool call maps to one operation.

**Options:** the model keeps copying the ranges into `remove_ranges`; new operations for silences and fillers.

**Why:** An hour of speech has over 400 pauses. Copying them takes the model about 12,000 tokens and more time than a run has. The purpose of rule 3 is kept: the document only changes through validated, recorded operations, and history, undo and the review card needed no change. An operation of its own would need the footage index, which operations don't know.

**Accepted downside:** The desktop's tools and two of its descriptions differ from the web app's. A call can lead to several operations.

**Revisit:** When a third such tool is wanted: then the common part may deserve an interface of its own.

## D-024. Parts of the footage index are used before it is complete

**Date:** 2026-12-26

**Decision:** Every layer can hold a part of its data, and whoever reads it says how far it goes (plan 15, 15-f, 15-g, 15-h). The transcript is made in parts of about a minute and next to shots and captions. All shots get a caption, spread over the file first, without a limit on their number (15-a).

**Options:** keep layers whole, and wait; a row per part in the project file; at most 200 captions per file, as before.

**Why:** Closing the app lost a whole layer, and nothing could be used until everything was done. Now an hour of speech is usable after about 15 s. An hour needs 360 captions, which took 14 minutes, so a limit isn't needed.

**Accepted downside:** The agent can edit on incomplete knowledge. It is told so, but may forget to pass it on.

**Revisit:** If captions cost money, or if an hour takes over an hour.

## D-025. A large project reaches the agent as an outline

**Date:** 2026-12-26

**Decision:** Above 60 clips and texts, or 12,000 characters of footage log, the prompt has an outline of bounded size, made of excerpts without a language model. Details come from tools (plan 15, 15-b, 15-j).

**Options:** a longer log; topics written by a model; only search.

**Why:** A cut-off log hid most of an hour, and the project alone took 130,000 characters. Excerpts cost nothing and are there at once.

**Accepted downside:** The outline shows only how each section begins. Finding where a topic ends takes the model several searches.

**Revisit:** If keeping a topic (case G5) stays unreliable: then topics written by a model (plan 15 §4.10).

## D-026. `src/planner/` is called `src/playback/`

**Date:** 2026-12-27

**Decision:** The folder that works out what is on the screen and in the sound at each moment is `src/playback/`, with the library `playback`, `tests/playback_test.cpp` and `tests/cases/playback/`. The library of `src/engine/`, which had that name, is now `engine`, with `tests/engine_test.cpp`. No behaviour changed.

**Options:** keep `planner`; `composition`; `playback_plan`; `playback`.

**Why:** "Planner" sounded like a part of the agent, which our documents also called a planner. The agent never uses this folder.

**Accepted downside:** `playback` also names the playhead of the window (`src/app/editor/playback`) and the playback test. The folder itself plays nothing: that is `src/engine/`. Older plans and results keep the old name.

## D-027. A clip's properties are optional fields with whole numbers

**Date:** 2026-12-29

**Decision:** Speed, sound, picture, look, transition and keyframes are optional fields of `Clip`. Absent means the default. All values are whole percents, degrees or ms. The params struct of `set_clip_properties` is the only list of them ([plan 10](plans/10-editing-toolkit.md), T1 and T2).

**Options:** a registry of properties, effects and transitions with free parameters, as planned for the web app; fractions such as 0.5.

**Why:** The registry existed to keep Python and TypeScript alike. With one language, the struct gives the schema, the limits, the checks and the agent's descriptions. Old projects and all cases stay as they are, without a new schema version. Whole numbers need no rule about rounding, and models write them reliably.

**Accepted downside:** `Clip` has many fields. Older versions of the app drop those they don't know. 33.3 % can't be said.

**Revisit:** When effects are wanted that one clip can have several of.

## D-028. A clip with a speed stores its length

**Date:** 2026-12-29

**Decision:** `retime` holds the speed and the length on the timeline. Positions inside the clip are measured from its middle (T3).

**Options:** calculate the length from source range and speed, and correct neighbours by 1 ms after splits and cuts.

**Why:** Splits and cuts work in timeline time as before, so pieces always fit together exactly.

**Accepted downside:** The length and the source range can disagree with the speed by a rounding, which `validate_document` allows within limits. Nobody may use `source_out_ms - source_in_ms` as a length.

## D-029. A new speed moves what follows

**Date:** 2026-12-29

**Decision:** A change of speed ripples like a trim. `ripple=false` leaves the rest where it is, for clips above the main video (T5).

**Options:** always ripple; never.

**Why:** Slowing a clip of the main video must not overlap the next one. Slowing B-roll must not tear a gap into the video below.

**Accepted downside:** Clips over each other only change together if they end together; otherwise the edit is refused.

## D-030. Our own beat tracker

**Date:** 2026-12-29

**Decision:** `src/analysis/beats.*` finds beats with the method of Ellis (2007), written new, with the sound's bass counted as much as the whole. It only runs on files without video, and gives no downbeats (T9, T10). It had to pass a test on two real songs first ([results](plans/results/10-beats.md)).

**Options:** `aubio` (GPL), `librosa` (Python), *Beat This!* (a neural network that would have to be shipped and converted).

**Why:** The first two can't go into the app. The method is about 200 lines and uses FFmpeg's Fourier transform, which we ship anyway.

**Accepted downside:** One tempo per file. Very fast and very slow songs are counted at half or double speed. Two songs are a small test.

**Revisit:** If it fails on songs that people use: then *Beat This!*.

## D-031. A transition is a field of the clip that comes in

**Date:** 2026-12-29

**Decision:** `transition_in` says type and length. The clips stay where they are; the picture beyond a cut comes from the file, or is its first or last picture held. A transition that doesn't fit is kept and has no effect (T12 to T14).

**Options:** transitions as objects with ids and three operations; refusing them without unused footage; shortening or removing them when the clips change.

**Why:** A field moves, goes and is copied with its clip, and no edit has to repair it. Removing it for good would have lost the next clip's transition on every drag of an edge.

**Accepted downside:** A held picture can be seen standing still. The user can have a transition that isn't seen; the window says so.

## D-032. Looks are values of the whole clip

**Date:** 2026-12-29

**Decision:** Brightness, contrast, saturation, warmth and shake are five numbers of a clip. For a moment only, split around it (T16).

**Options:** a list of effects with time ranges.

**Why:** It needs no new kind of object, editor or tool, and answers the usual requests ("warmer", "black and white", "shake on the impact").

**Accepted downside:** No order, no stacking, one speed of shaking. LUTs and blurs need something else.

## D-033. Keyframes are a list of their own

**Date:** 2026-12-29

**Decision:** `animations` on clips and texts, set by `set_keyframes`. They take timeline times and store source times on clips. A clip's property has a value or keyframes, never both (T17, T18).

**Options:** a field that holds a value or keyframes.

**Why:** The plain fields stay simple for everyone who reads them. In source time, keyframes stay on what they were made for when the clip is trimmed, split or moved.

**Accepted downside:** Opacity and size of texts exist only as keyframes; a constant one is a single keyframe.

## D-034. The tools work out cuts on beats

**Date:** 2026-12-29

**Decision:** `get_beats` divides a stretch of the timeline into a wanted number of parts, each cut on a beat, and `find_highlights` gives source ranges of a wanted length. The model only pairs them.

**Options:** as in plan 10: the model gets all beats and chooses.

**Why:** With the beats alone, the model calculated for minutes and ran out of time in all of 5 runs. The same lesson as D-023: models are bad at arithmetic over many numbers.

**The same for rules:** what can be checked goes into a check of the tool or of the finished edit (`fade_past_video`), not into the prompt, where it changed answers to other requests.

**Accepted downside:** All parts are about equally long. "Faster cuts at the drop" needs the model to ask for two stretches.

## D-035. A project opens on the Agent tab

**Date:** 2026-12-29

**Decision:** The panel at the right shows the agent when a project opens, every time ([plan 19](plans/completed/19-agent-tab-default.md)). The order of the tabs, ⌘1 and ⌘2 stay, and selecting a clip doesn't switch to the inspector.

**Options:** open on the inspector, as before; remember the last tab; switch to the inspector when a clip is selected; show both panels at once.

**Why:** The agent is half of what the app is about and was hidden behind a small tab. Switching by itself would hide the conversation, also while the agent works or a proposal waits for review.

**Accepted downside:** One more step to a clip's properties: ⌘1, or a click on Inspector.

**Revisit:** If users look for a clip's properties in vain.

## D-036. Claude is the app's default model

**Date:** 2026-12-29

**Decision:** Without other settings the app asks `https://api.anthropic.com/v1`, with `claude-sonnet-5-6` for the agent and `claude-haiku-5-5` for captions. The user asked for it. Each user enters a key of their own. `.env` still points development builds and the evaluations to NRP.

**Options:** stay with NRP and `qwen3-small`; a client for Anthropic's own API.

**Why:** Claude answered in under a second in a first test, and Anthropic accepts the OpenAI format that `ChatClient` speaks. These models refuse `temperature`, so the client leaves it out when a server says so, without knowing any model's name.

**Accepted downside:** It costs money per request, and every step of a run sends the whole conversation again. The evaluations judge another model than the one people use.

**Revisit:** If costs matter: then Anthropic's own API, which can cache the conversation.

## D-037. Effects are a list on the clip

**Date:** 2026-12-30

**Decision:** A clip has an ordered list of up to 8 effects ([plan 21](plans/completed/21-effect-list.md)). Each has a type, on or off, and at most four whole numbers (amount, size, angle, hue). One table in `src/document/effects.cpp` says what a type has; the operation, the invariants, the agent's description and the window read it. One operation, `set_effects`, changes the list. One shader draws all effects, from one picture into the next. This ends D-032 for new effects; the five look fields stay and come before the list.

**Options:** one more field per look (D-027, D-032); a typed struct per effect; free settings by name; an id per effect with operations of its own; Core Image or FFmpeg's filters; moving the look fields into the list.

**Why:** A new effect takes a table row and a shader case instead of about ten places. The user chooses the order. Blur and glow need neighbouring pixels and several passes, which a field in `video.frag` can't give. Four fixed settings keep the schema small enough to send to the model with every call.

**Accepted downside:** An effect with a fifth setting needs a new optional field. Usual values can't change after a release, because documents don't store them. Look and effects are two places in the window. An effect lasts the whole clip until plan 28.

**Revisit:** If effects need curves or colours, or if the list grows past about 40: then the lines per type move from the tool's description into a tool that looks them up.

## D-038. The clipboard holds ids

**Date:** 2026-12-30

**Decision:** Copy remembers which clips and texts were selected. Paste and duplicate are the operation `copy_items`, which copies them as they are at that moment ([plan 22](plans/completed/22-quick-edits.md)).

**Options:** the clipboard holds whole clips, and an operation takes them as input.

**Why:** The window and the agent use one route, and no operation has to check a whole clip that comes from outside.

**Accepted downside:** What was deleted can't be pasted, so there is no "cut" (⌘X). Nothing can be pasted into another project.

**Revisit:** If people miss ⌘X or copying between projects.

## D-039. Roll, slip and slide are one operation

**Date:** 2026-12-30

**Decision:** `roll_slip_slide` has a `mode` (plan 22).

**Options:** three operations.

**Why:** Every operation is a tool of the agent, and every tool costs tokens in each request. The three share their input and most of their checks.

**Accepted downside:** `by_ms` is source time for `slip` and timeline time for the others; the description has to say so.

**Revisit:** If a model confuses the modes. The first evaluation didn't show that ([results](plans/results/22-quick-edits.md)).

## D-040. A third tool that cuts by rule keeps the pattern of D-023

**Date:** 2026-12-30

**Decision:** `split_at_shots` works out its places in the app and records ordinary `split_clip` operations, like `cut_silences` and `cut_fillers`. D-023 asked for a new look at this point: the three stay in `bulk_cuts`, without an interface of their own.

**Options:** a common interface for tools that lead to several operations.

**Why:** What they share is small and already in functions of one file. The third needed no change to history, undo or review.

**Accepted downside:** As in D-023.

**Revisit:** When such a tool needs something these three don't share, or is wanted in the window.

## D-041. Captions are texts with word times

**Date:** 2027-01-01

**Decision:** A caption is an ordinary text with an optional `words`, the time of each word, on an overlay track marked `captions` (plan 23). A project has at most one such track. Captions are made once and don't follow later cuts.

**Options:** a track kind of its own; captions worked out from the transcript at every moment; the time of each word stored in the text itself.

**Why:** Moving, ripple, undo, drawing and the timeline worked without new code. Captions worked out live would follow every cut, but a corrected word would have no place to be stored.

**Accepted downsides:** After a cut, captions of the part that was removed stay and lie under the later ones until captions are made again, and corrections are lost then. The dialog and the agent say so. A second language needs a change.

**Revisit:** If people often forget to make them again. A check in `find_issues` would be the first step.

## D-042. Fonts are those of macOS

**Date:** 2027-01-01

**Decision:** A text has one of 12 fonts: the bundled DejaVu Sans and 11 that come with macOS. The document stores a name of ours (`avenir_next`), and `text_painter` has the table from name to font family (plan 23).

**Options:** ship free fonts with the app; offer every font on the Mac.

**Why:** Nothing to ship or license. Any font of the Mac would make projects look different on another one, and the agent needs a short list to choose from.

**Accepted downsides:** Apple can change or remove a font. Then the bundled one is used.

**Revisit:** If the app is built for another system, or someone needs the font of their brand.

## D-043. One type for tools that plan edits

**Date:** 2027-01-01

**Decision:** `make_captions`, `cut_silences`, `cut_fillers` and `split_at_shots` are all a `PlannedEditTool`: a function that works out a `PlannedEdit`, a list of ordinary operations. This follows D-040, which asked for a new look when such a tool is wanted in the window.

**Options:** a second pattern for captions only; leaving the general part in `bulk_cuts`.

**Why:** The window calls `plan_captions` directly, so the user and the agent get the same captions with the same usual values.

**Accepted downside:** `app` now includes `agent/tools/` for something that isn't the agent.

**Revisit:** If a planned edit needs a choice by the model in the middle.

## D-044. Evaluations repeat only what is unclear

**Date:** 2027-01-01

**Decision:** `eval_agent` runs each case twice, and three times more only if the two disagree; then the bar is 4 of 5. While working, only the affected cases run. One full run per plan, at the end.

**Options:** five runs of everything, as before; one run per case; more runs side by side; a faster model or no thinking for the evaluations.

**Why:** The user found several full runs of 10 to 13 minutes unacceptable. At temperature 0, 17 to 18 of 22 cases made the same edits in all five runs. Replayed with the times of two full runs of plan 23, the new rule takes about 6 minutes and 46 to 48 runs instead of 110. The first real one took 7.2 minutes and 50 runs, and found both unstable cases ([report](plans/results/20-agent-eval-2027-01-01.md)). One run per case is faster still, but hid an unstable case in both. More side by side is against NRP's rules. Another model or no thinking would judge something that isn't the app.

**Accepted downside:** A case that passes only most of the time can pass twice and look stable. In the replay that gave at most one wrong verdict in four full runs.

**Revisit:** If a case that passed turns out to be unstable in use. Two wordings of a request would say more than repeating one.

## D-045. A slow answer of the model is kept

**Date:** 2027-01-01

**Decision:** A request to the model may take until its deadline: that of the run, or 90 s for the caption of a shot. Only reaching the server has a limit of its own, 10 s (plan 20, step a).

**Options:** a higher limit per answer; streaming, and giving up when nothing comes for a while.

**Why:** After 90 s the app threw the answer away and asked the same again, which took as long again. A model that thinks for 3,000 tokens at 27 per second needs 110 s, so such a run could never end. A higher limit would do the same later. Streaming is better and comes with plan 30.

**Accepted downside:** If a server takes the request and is then gone, the run waits until its 5 minutes are over.

**Revisit:** With plan 30.

## D-046. Every answer of a model is streamed

**Date:** 2027-01-01

**Decision:** The model clients ask for every answer as a stream, also for captions and the test in Settings. There is no second way for whole answers (plan 30).

**Options:** whole answers, and a token count that jumps after each call; streaming only for the agent.

**Why:** The user wants to see the count rise while the model thinks. A call takes 9 s in the middle and up to 115 s, and most of that is thinking. One way for all needs one parser per kind of server instead of two.

**Accepted downsides:** A server that can't stream no longer works. An answer can break off in the middle, and is then asked for again.

**Revisit:** If someone needs such a server. Giving up when nothing comes for a while (D-045) is possible now, but Claude can be silent while it thinks.

## D-047. One number for all tokens, sent and written

**Date:** 2027-01-01. What the number counts was changed by D-051.

**Decision:** The window shows the sum of everything a request sent and wrote, while it runs and under the finished turn, also if it failed. What was sent, cached and written is in the hover text.

**Options:** only what is new or written; two numbers; hiding it when the run ends.

**Why:** It is what the servers count. The user chose it, knowing that each call sends the conversation again.

**Accepted downside:** It looks high: about 33,000 for an average request.

**Revisit:** If prices are shown. Cached tokens cost less, so the sum says little about money.

## D-048. The app says what the agent is doing, and estimates the count meanwhile

**Date:** 2027-01-01

**Decision:** Each tool has a few words in a table ("Cutting the pauses"), shown as soon as the model begins to call it. During a call the token count is an estimate by size that is a little low; the exact count replaces it. The number never goes back.

**Options:** the model's words only; its thinking; a second model that sums it up; a field on each kind of tool.

**Why:** The model wrote nothing for the user in 0 of 49 answers with tool calls. Its thinking is long, has ids, and doesn't come from Claude at all. The table always works and costs nothing.

**Accepted downside:** A new tool needs one more line. A test says so.

**Revisit:** If the words of the table are wrong too often because one tool does many things.

## D-049. The model's own sentence, if it is usable

**Date:** 2027-01-01

**Decision:** If a model writes text before its tool calls, the first line replaces the words of the table, if it has at most 120 characters and none of `_`, `` ` ``, `{`. The prompt doesn't ask for it.

**Options:** always the table; asking for it in the prompt; a tool for the model to say something.

**Why:** "Cutting the pauses so it moves faster" says more than "Cutting the pauses", and it comes in the same answer. A tool of its own would cost small models a whole extra call. Asking in the prompt was built, tried and taken out the same day: with it, one case that used to pass fell below 4 of 5, and only 13 of 62 answers had a usable sentence ([results](plans/results/30-agent-progress.md)).

**Accepted downside:** `gemma4-12b` never writes one unasked (0 of 49 answers), so with it the user always sees the words of the table.

**Revisit:** When a stronger model is the usual one: try the sentence in the prompt again.

## D-050. Claude through Anthropic's own API

**Date:** 2027-01-01

**Decision:** If the server is `api.anthropic.com`, the app uses Anthropic's own API (`ClaudeClient`), for every other one the OpenAI-compatible one. The server's address decides, never the name of a model.

**Options:** the OpenAI-compatible address for Claude too, as before.

**Why:** Only its own API says how many tokens Claude has thought so far, and the user wants to see that. It also has prompt caching, which the other address lacks: each call there pays for about 16,000 tokens of prompt and tools again.

**Accepted downsides:** A second form of messages and chunks to maintain. The count is a beta; if it ends, the app goes on without it. The conversation with Claude keeps all frames, because nothing in it may change afterwards.

**Revisit:** If the OpenAI-compatible address gets both.

## D-051. The window counts new tokens

**Date:** 2027-01-01

**Decision:** The number in the window is what the servers had to work through: sent without cached, plus written. What was sent, cached and written in all stays in the hover text. What a call sent is added when it ends. This replaces the sum of D-047.

**Options:** the sum, as before; only what was written.

**Why:** Each call sends the rules, all tools and the conversation again, about 15,000 tokens before the user's request. 83 to 92 % of it came from the cache in the evaluations, so the sum said 31,000 for "trim the first 5 seconds". The user found that odd and chose this.

**Accepted downsides:** The number jumps at the end of a call that wasn't cached, often the first one. A server that doesn't report its cache looks as expensive as before.

**Revisit:** If prices are shown.

## D-052. The model gets optional fields without `anyOf`, and the looks of texts once

**Date:** 2027-01-01

**Decision:** `tool_definitions` turns `anyOf: [T, null]` into T. The `style` of `add_captions` only points to that of `set_text_style`. Checking the params is unchanged: null and all fields of the style are still accepted.

**Options:** changing the schemas themselves; sending only the tools that fit a request; fewer fields.

**Why:** With `gemma4-12b` on NRP, `anyOf` is dropped on the way to the model. A test tool with 2 or 42 allowed values in an optional field had the same 59 tokens, and the model said that no values are listed; without `anyOf` it listed them. The schemas themselves also serve the checks and the comparison with the web app. Choosing tools per request can leave out one that is needed, and a changed list can't be cached.

**Accepted downsides:** The types, limits and values of optional fields now cost tokens that were silently missing before. To style captions in `add_captions`, the model has to read another tool. The model now uses fields it couldn't see before: it put songs on a track made with `new_track`, which can't switch `sync_lock` off, until the prompt said to use `add_track` ([results](plans/results/30-tool-definitions.md)).

**Revisit:** If a server needs `anyOf` to accept null.

## D-053. Pictures are read with ImageIO; their clips have no edges

**Date:** 2027-01-01

**Decision:** PNG, JPEG, HEIC, WebP, TIFF and BMP files are media like videos, read with macOS's ImageIO. A picture's natural length is 5 s, but its clips can be pulled out on both sides without a limit: their source range may begin below 0 and go past 5000. `source_limits` says what is allowed for a file.

**Options:** turning each picture into a video file; FFmpeg with zlib for PNG; a pretended length of hours with clips that start in its middle; a clip type of its own, without a source range.

**Why:** Our FFmpeg has no PNG decoder, and doesn't put the tiles of a phone's HEIC together. A video file would lose transparency and sharpness. With a source range like any other, splitting, rolling, joining, keyframes and transitions work on pictures without a second version of each. A pretended length of hours needed a rule in every place that shows or searches source times.

**Accepted downsides:** The agent can see negative source times, if the start of a picture was pulled out. Code that took 0 and `duration_ms` for a file's edges is wrong for pictures, and nothing but the rule says so. ImageIO exists only on macOS.

**Revisit:** If animated pictures, SVG or transparent videos are added.

## D-054. Shapes are a second list on overlay tracks

**Date:** 2027-01-01

**Decision:** `OverlayTrack.shapes` is a list next to `items`, which stays the list of texts. Shapes lie below the texts of their track and may overlap. They are drawn from a formula on the GPU. Their places and sizes are decimals in percent of the canvas, the first decimals in the document.

**Options:** one list of texts or shapes; shapes as clips with made-up media; shapes as texts without letters; painting them like texts.

**Why:** More than 30 files use `items` as a list of texts, and a second list leaves them alone. Made-up media would need exceptions in adding, finding and indexing files. A painted shape that grows would be a new image at each size. A progress bar is 1.5 percent high, and a cinema bar 12.81, which whole percents can't say.

**Accepted downsides:** Whoever goes through an overlay track must think of both lists, and the compiler doesn't help. A shape can't lie over a text of its own track; it needs a track above.

**Revisit:** If a third kind of item comes (stickers, drawings): then one list with a kind for each may cost less.

## D-055. Export options aren't part of the document

**Date:** 2027-01-01

**Decision:** Format, size, quality, part and captions of an export are an `ExportOptions` struct in the request. The app remembers the last ones in its preferences, except the part and the caption track, which belong to one project.

**Options:** storing them in the project; named presets that the user can save.

**Why:** They don't change what the video is, so they don't belong in the history: undo would take back a file format. One project is often exported in several ways.

**Accepted downsides:** A project doesn't remember how it was exported. The agent can't see or set the options.

**Revisit:** If users want their own presets, or the agent is to export.

## D-056. A vertical version is a copy

**Date:** 2027-01-01

**Decision:** A project has one size. `resize_project` changes it, and "Make a Vertical Copy…" makes a second project file with the other size. Clips are enlarged until they fill the picture, with `scale_percent` and not with `fit` cover.

**Options:** several canvases in one project; choosing the shape only at export; bars instead of cropping.

**Why:** Several canvases need nested timelines or different places per canvas for every clip and text. Choosing at export leaves no way to correct what is cut off. With a scale, `x_percent` brings a subject at the side into view; `cover` cuts first and then moves, which would show black.

**Accepted downsides:** Later edits must be made in both files. The middle is kept even if the subject is at the side. The user hasn't confirmed this one by one.

**Revisit:** With plan 28 (following a subject), or if nested timelines come.

## D-057. Clips with a speed are heard

**Date:** 2027-01-01

**Decision:** A clip between 25 and 400 % speed is heard, with its pitch kept, also in projects made before. Outside that range it stays silent. This ends the web app's rule that every clip with a speed is silent.

**Options:** keep them silent; heard only if the user switches it on; let the pitch change with the speed.

**Why:** Talking at 125 % is a common wish, and a silent clip looks like a bug. FFmpeg's `atempo` keeps the pitch and needs no library beyond ours. Words, silences, captions and cuts follow the speed by the same function (`is_speed_heard`), so they work there too.

**Accepted downsides:** Old projects with slowed or sped-up clips sound different until those are muted. `atempo` moves very short sounds: up to 24 ms at 50 % and 57 ms at 25 %, measured with sounds of 50 ms.

**Revisit:** If slow speech sounds bad enough that people mute it.

## D-058. Ducking is live

**Date:** 2027-01-01

**Decision:** A track has `duck_percent`. The mixer makes it quieter while the sum of the tracks without it is above -40 dBFS, in steps of 10 ms. Nothing about it is stored but this number.

**Options:** volume keyframes on the music, worked out from the transcript; ducking by recognised speech; FFmpeg's `sidechaincompress`.

**Why:** Keyframes are out of date after the next cut, and need a transcript. By level it works without an index and for any language. Its own small state machine gives the same result after a jump, which a compressor with a memory doesn't.

**Accepted downsides:** Any sound counts: noise from B-roll ducks the music too, so that track has to be muted. Starting to play costs the key of the 1.5 s before (8 ms more in the measurement).

**Revisit:** If people want to choose which tracks count.

## D-059. Loudness is a volume in the document

**Date:** 2027-01-01

**Decision:** `level_clips` and `set_loudness` work out volumes from the loudness layer of the index and store them as ordinary volumes: one per clip, and one for the whole video (`sound.volume_percent`). The mixer never adjusts loudness by itself.

**Options:** FFmpeg's `loudnorm` at export; storing a target and following it while playing.

**Why:** Preview and export stay the same, the user sees and can change the number, and undo works. `loudnorm` needs to read the whole video twice, or changes the loudness within it.

**Accepted downsides:** It is an estimate without effects, pan, ducking and the limiter, and a later edit doesn't keep it. In the test the exported file is within 1.5 LU of the estimate.

**Revisit:** If estimates with many effects are too far off: then measure the mixed sound instead.

## D-060. Made files are a cache; the document holds the recipe

**Date:** 2027-01-02

**Decision:** Stabilising, picture noise, deinterlacing, smooth slow motion and voice isolation are a few numbers in `Clip.processing`. The app makes the files for them in the background, in `~/Library/Caches`, named by a hash of the original's content, the recipe and the range. They hold only the part of the file that the clip shows, with 2 s more on both sides.

**Options:** put each made file into the media library; work on whole files; stabilise while drawing.

**Why:** Transcript, beats and clips belong to the original, and each change of a strength would leave a file behind in the library. An hour of footage would be worked on for a clip of ten seconds. A cache can be deleted at any time, needs no table in the project file, and a project that moves to another Mac works there. One mechanism serves pictures and sound.

**Accepted downsides:** The first look at a change takes as long as the work. An export has to wait for files, or fail. Encoding once more costs some quality. Smooth slow motion can't be made again on a Mac before macOS 15.4, so such a project can't be exported there until it is switched off.

**Revisit:** If people change strengths so often that waiting hurts: then stabilise while drawing, with a stored path of the camera.

## D-061. A folder `processing/`

**Date:** 2027-01-02

**Decision:** What makes files from originals is in `src/processing/`. It may include `document` and `media`; `app` and `cli` may include it. The engine and the export get only paths, through a plain struct in `media/`. Which clips need a file is a question about the document, so it is answered in `document/`, and the export can ask it too.

**Options:** put it into `media/`, `engine/` or `analysis/`.

**Why:** D-021 asks for a decision before a new dependency. `media/` reads files and has no Vision, Metal or audio units. The engine plays in real time and would depend on slow makers. `analysis/` finds out about footage and changes nothing.

**Accepted downsides:** The camera's movement is measured here although shots and motion are measured in `analysis/`, and cuts are found a second time.

**Revisit:** If a made file needs something from the footage index.

## D-062. What a clip can't have is left out when its properties are copied

**Date:** 2027-01-02. Decided while building, not confirmed by the user.

**Decision:** `copy_properties` and `replace_clip` leave out processing that the clip can't have (picture fields on a still, the voice of a file without sound, smooth slow motion new to a clip on a Mac that can't make it) and do the rest. `set_processing` refuses such a field. Taking something away is always allowed.

**Options:** refuse the whole copy; copy it anyway.

**Why:** Who copies a look wants the look, and one clip among forty that is a photo shouldn't stop it. Who sets one field names it, so an error helps. Copying smooth slow motion anyway would block the export on this Mac.

**Accepted downsides:** Nothing says what was left out; the inspector shows it.

**Revisit:** If people miss a message.

## D-063. Masks are measured in the file's picture

**Date:** 2027-01-01

**Decision:** The places and sizes of a mask are thousandths of the file's upright picture, at times of the source. Turning, corners and the soft edge are applied in pixels on the canvas, after the clip's own fit, place and flips. The mask of a clip comes before its effects.

**Options:** percent of the canvas; places relative to the picture as it is drawn; masks as shapes on a track of their own.

**Why:** What a mask covers is in the picture: a face, a sign, the edge that is cut off. So it stays right when the clip is moved, scaled, flipped, split, trimmed or put into a project of another format, and the face finder gives its boxes in the same way. Percent of the canvas would need new numbers after each of these. The angle is applied last, or a turned rectangle would become skewed in a stretched picture. With the mask first, a glow shines over the cut edge, which is what people expect of a cut-out picture.

**Accepted downsides:** A circle has different numbers for its width and height, which the agent has to work out from the file's size. In another file the same numbers show something else, so `replace_clip` keeps only the place, without the movement.

**Revisit:** If a mask should stay where it is on the canvas while the clip moves below it.

## D-064. A clip is stabilised or has masks that move, never both

**Date:** 2027-01-02. Agreed with the user (plan 29 §4.8a).

**Decision:** Whoever asks for both gets an error that names the clips and the way out (`mask_moves_when_stabilised`), from `set_processing`, `set_mask` and `copy_properties`. An area with more than one place counts as moving, and so does one in which faces were searched, also on an effect that is switched off. Areas that stand still are allowed.

**Options:** move the masks along with the calmed picture; find the faces again in the made file; allow both with a warning.

**Why:** Masks are measured in the original, and stabilising moves its picture by up to an eighth at the usual strength. A blur beside its face is worse than no stabilising. Moving the masks along would need the path of the camera in the document or in the playback rules. Not an invariant, because an invariant ends the agent's whole run instead of telling it what to do.

**Accepted downsides:** An area that stands still can lie beside its subject too; the window and the agent say that it must be checked.

**Revisit:** If people want both often.

## D-065. Tracking fills in ordinary masks and keyframes

**Date:** 2027-01-02. Agreed with the user (plan 28 §2).

**Decision:** Finding faces is a layer of the footage index, made once. `blur_faces` and `follow_face` turn it into an effect with a mask that has places, and into keyframes for size and place. The document doesn't know what a face is, and has no connection to the index.

**Options:** a "follow this face" in the document that is worked out while drawing; keyframes made by a tracker for any object.

**Why:** Preview and export need nothing new, the user can change each place by hand, and a project opens the same way if the index is missing or a later version of macOS finds other faces. Trimming and undo work as for every mask.

**Accepted downsides:** If the faces are found anew, the clips don't change until the tool runs again. Many places make the document larger (0.5 MB for 100 clips of a long interview). Who is blurred already has to be worked out from where the mask is.

**Revisit:** If people want to follow other things than faces.

## D-066. Where faces weren't looked for, everything is blurred

**Date:** 2027-01-02. Agreed with the user (plan 28 §2); how it works at a full cut was decided while building and isn't confirmed.

**Decision:** The mask of blurred faces stores the part of the file that was searched, and outside it the effect covers the whole picture. Where eight areas aren't enough on both sides of a cut, two faces share a larger one. Taking this effect off is only possible with `blur_faces` or by removing it in the list.

**Options:** no blur outside; only a warning; blur less exactly at a cut.

**Why:** Too much blur is seen at once and repaired with one click. A face that should have been hidden is noticed by somebody else, after the export.

**Accepted downsides:** A clip that is trimmed by more than 30 s suddenly is blurred as a whole. A clip in which no face was found gets nothing, so there a face can appear without a warning.

**Revisit:** If people are confused by it although the clip says "Blur faces again".

## D-067. The usual blur on a face grows with the face

**Date:** 2027-01-02. Decided while building, not confirmed by the user.

**Decision:** A new blur on faces has an amount of a fifth of the largest face's height in thousandths of the picture, between 60 and 100. If 100 isn't enough, or a smaller amount was asked for, the answer says that the face may still be recognised.

**Options:** always 60, as planned; always 100; a blur whose radius goes by the size of its mask.

**Why:** The radius goes by the picture. At 60, a real face over half of the picture high could be recognised. Always 100 would look coarse on small faces. Another radius would change the effect itself, which is fixed once released (D-037).

**Accepted downsides:** Two clips of one person can be blurred to different degrees. Even 100 doesn't hide a face that fills the picture; `pixelate` hides more.

**Revisit:** After trying it on real close-ups.

## D-068. Transitions get both pictures

**Date:** 2027-01-01

**Decision:** A transition that mixes two pictures is one layer of the scene with both of them. Each is drawn into a picture of its own with its effects, and one shader mixes the two. The types are rows of a table, like the effects. Dips, `blur_dissolve` and `glitch_cut` stay ordinary layers.

**Options:** two layers with a mask on each; a shader for each transition; transitions as effects on one clip.

**Why:** A push, a whip pan or a cloudy wipe needs to read both pictures at any place. With two layers the lower one shows through at a soft edge, and something below the track shines through. One table gives the operation, the prompt, the window and the evaluations the same types.

**Accepted downsides:** Two more work pictures of the canvas's size during a transition, and two decoders at once, as a dissolve has. A new type needs a row, a name in the schema and a case in the shader.

**Revisit:** If a transition needs more than one pass.

## D-069. Changing speed is a list of points

**Date:** 2027-01-02

**Decision:** `Retime.points` says what a clip shows at some of its moments; between two of them time runs evenly. Ramps, backwards, freezes, loops and exact lengths are all such lists, made by one operation, `retime_clip`. What one constant speed says just as well is stored without points. Such clips are trimmed by the timeline (`new_start_ms`, `new_end_ms`).

**Options:** speeds with curves in the document; speed as a keyframed property; freezes as pictures of their own; a file made for each clip that runs backwards.

**Why:** Every question, such as which moment is shown now or how long the clip is, needs one multiplication on a line. With curves it needs an integral, in many places. Cutting a list gives two lists. Nothing has to be made before a clip can play backwards: measured at 1080p60, no picture was late.

**Accepted downsides:** A ramp is 16 steps and not quite smooth. It can't be changed as a ramp later, only made anew. In loops and freezes one moment of the file has several times, so new keyframes are refused there. Backwards at 4K60 the preview shows the nearest picture a third of the time, and it takes up to 500 MB per clip.

**Revisit:** If users want to edit the curve itself, or if 4K backwards has to be smooth (then a file made for it, plan 29).

## D-070. Sound along points has a stretcher of its own

**Date:** 2027-01-02

**Decision:** `LineStretch` makes the sound of clips with points from short overlapping pieces. Each is taken from where the points say and moved by up to 10 ms so that it continues the one before. Constant speeds stay with FFmpeg's `atempo` (plan 25).

**Options:** `atempo` with a tempo that changes; sound that changes its pitch with the speed; silence.

**Why:** `atempo` only counts lengths: in a trial, sounds of a ramp came up to 200 ms early. Here every piece starts from its own line, so sound and picture can't drift apart, and backwards is the same rule.

**Accepted downsides:** About 250 lines of our own. Below 100 % a short sound can be up to 23 ms early. Nobody has listened to it yet.

**Revisit:** If it sounds rough with music or footsteps: longer or shorter pieces. If it is better than `atempo`, use it for constant speeds too.

## D-071. A person is cut out with a second video

**Date:** 2027-01-02

**Decision:** For the document a person is one more shape of a mask, `person`, an area without places. Where the person is, is a small grey video beside the picture: Vision makes it once in the background, by the mechanism of plan 29, and preview and export play it together with the picture. It is found in the picture that is shown and used only with that one. Until it is there, a clip without its background isn't shown, and the export waits.

**Options:** find persons while playing; store the outline as shapes in the document; take the outline from the original and move it along with the stabilising; show the whole clip until it is ready.

**Why:** Finding a person takes about 20 ms a picture, and at 60 fps there are 16 ms for everything. An outline is a picture and not a shape, and for a minute of video it would make the document many megabytes large. As one more shape everything that masks can do already works: limiting any effect, inverting, copying, undoing. Every step that moves the picture, such as stabilising, would otherwise have to tell the outline how. And a clip that is shown whole shows just what should be gone.

**Accepted downsides:** A clip needs two decoders, and four in a dissolve. Another strength of stabilising makes a new outline too. A long clip can't be seen for minutes. All persons count, nobody can be picked, and photos don't work. An effect that moves the picture, such as a mirror, must come after the one that is limited to a person.

**Revisit:** When the app no longer has to run on macOS 13: `VNGeneratePersonInstanceMaskRequest` separates persons. If the outline looks too rough on real footage: the setting `accurate`, one line in `person.mm` (and the maker's version).
