# Research: letting the agent see the video (2026-11-12)

Question: can the agent look at the footage and make edits from what it sees, given that sending a whole video with every prompt is expensive?

## What NRP offers (measured)

`GET /models` lists these vision-capable models: `qwen3-vl` (served as Qwen3.8-Flash-Next-FP8; `vision` is an alias), `gemma-vl` (Gemma 4 31B), `gemma4-12b`. `glm-5` rejects images. `kimi` timed out.

Probes ran on a synthetic test-pattern clip (`data/demo/first.mp4`), once each on the shared cluster. Treat the latencies as rough.

| Probe | qwen3-vl | gemma4-12b |
|---|---|---|
| 1 image, 512 px | OK, ~5 s, ~200 input tokens | OK, ~3 s, ~290 tokens |
| 4 labeled frames, 384 px | OK, ~9 s, 431 tokens | OK, ~17 s, 1115 tokens |
| Native `video_url` (8 s, 2 fps, 320 px, base64 mp4) | OK, ~32 s, 609 tokens | OK, ~60 s, 1226 tokens |
| Tool call from video ("split where the line first tilts up") | `split_clip(1000)`, 260 s | `split_clip(4000)`, 60 s (wrong) |
| Same, from 8 frames labeled "Frame at N ms" (0.5 s apart) | `split_clip(1500)`, 136 s | `split_clip(1800)`, 40 s |

Ground truth, from a 5 fps contact sheet: the line gradually bends and first rises at about 1.0 to 1.2 s.

Takeaways:
- Both models accept images, multiple images and raw video, and both make tool calls.
- Timestamp precision is limited by the sampling interval: expect errors of half a second to a second at 2 fps.
- Labeled frames worked at least as well as raw video.
- Qwen (a reasoning model) needs a large `max_tokens`; with 2000 tokens it returned empty content. It is slow: 2 to 4 minutes.
- Gemma 4 12B is faster but was less accurate on raw video.
- The current agent model `qwen3-small` is text-only.

## Approaches

1. **Send the whole video in the prompt.** Simplest to build. Cost and latency grow with length. It is re-sent on every request, and cut precision is limited by the sampling rate. Fine for clips under a minute or so; poor for long footage.
2. **Sampled frames with timestamp labels.** Works with any vision model. We control the fps, resolution and window, and the results can be cached. Contact sheets can pack many frames into one image.
3. **Index at upload, text to the agent.** When an asset is uploaded, a background job builds:
   - shot boundaries (FFmpeg scene score or PySceneDetect);
   - a vision-model caption for each shot;
   - a transcript with word timestamps (e.g. faster-whisper);
   - silences (`silencedetect`).

   The agent receives this as text. Each request is cheap and timestamps are exact, but fine visual detail is lost. This is the transcript-first model Descript's Underlord uses, and it matches root AGENTS.md rule 3 ("later, media metadata such as transcript, detected silences").
4. **"Look" tools (agentic search).** Read-only tools such as `view_frames(asset_id, start_ms, end_ms, count)` return labeled frames. The agent zooms from coarse to fine before it cuts. This is the pattern in Microsoft's Deep Video Discovery (global browse, then clip search, then frame inspect). It gives precise cuts and pays only for what is looked at, but needs a multi-turn loop with image results.
5. **Text planner plus vision model as a tool.** The current text model plans, and calls a `describe` or `locate` tool that a vision model answers in text. The planner stays cheap and swappable, at the cost of two model hops.

## Recommendation (not yet decided)

Combine approaches 3 and 4. Build the upload-time index first, starting with transcript plus silences and then shot list plus captions. Then add one read-only `view_frames` tool for verification and precise cuts.

Architecture impact:
- Perception tools are read-only, so they are a new tool category next to operations. Rule 3 still holds: the agent changes the document only through operations.
- OpenAI-compatible tool messages can't carry images, so `view_frames` results go in a follow-up user message.
- This needs a spec (design discussion, then `plans/03-...`) and an eval comparing `gemma4-12b`, `qwen3-vl` and `gemma-vl` on real footage, not test patterns.

## Sources
- Qwen3-VL Technical Report (explicit text timestamps; 2 fps / 2,048-frame eval settings; 256K context): https://arxiv.org/pdf/2511.21631
- Deep Video Discovery, NeurIPS 2025 (multi-scale index + browse/search/inspect tools): https://arxiv.org/html/2505.18079v4
- Descript Underlord (transcript-based agent editing): https://help.descript.com/hc/en-us/articles/36803785502221-Underlord-beta-Your-AI-co-editor-in-Descript
- Survey of agentic editors (LAVE, AssistEditor, scenedetect front ends): https://arxiv.org/pdf/2505.12237, https://arxiv.org/pdf/2403.06070
