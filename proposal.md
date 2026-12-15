# Agentic Video Editor: a timeline editor with an editing agent

CMSC389A · Fall 2026 · Two-person team

Revised proposal. This replaces our earlier RangeTrace (infrastructure security investigator) proposal; the instructor approved the change of topic. It describes the project as built, as of December 4, 2026.

## Problem, users, and pitch

Editing spoken video (talks, tutorials, interviews, vlogs) is mostly tedious, precise work: finding the pauses, cutting the "ums", trimming to the moment someone starts a sentence, placing a title over the right shot. Conventional editors make every one of these a manual hunt along the timeline. Chat-based AI tools can describe an edit but usually cannot carry it out on a real project, and when they do, the user cannot see or undo exactly what changed.

Pitch: a browser video editor with two ways to edit the same project. The user can work like in any ordinary editor (media library, preview, multi-clip timeline), or type a request such as "cut all the silences" or "add a title 'Intro' over the first shot", and an agent carries it out. Every agent edit appears on the same timeline and can be adjusted or undone in one step.

Our target users are people who edit spoken-word video and want the repetitive cuts done for them, without giving up control of the result. The editor runs as a local Docker Compose stack (API, database, frontend); the language model is served by NRP's managed LLM API.

## Features and scope

Users can:

- Create, open, and delete projects.
- Upload video files (up to 2 GB), which are probed, analyzed, and given a low-resolution preview proxy automatically.
- Arrange clips on a timeline: add, trim, split, move (with "make room" drag that shifts neighboring clips), delete, and cut many ranges at once.
- Add, edit, and delete text titles with size, color, position, and an optional background box.
- Preview the edit with gapless playback and frame-accurate playhead scrubbing.
- Undo and redo any edit group, and review the edit history.
- Ask the agent for an edit in natural language, watch it run, read its summary and stated assumptions, and undo the whole agent edit in one click.
- Export the project to an MP4 (H.264 + AAC) and download it.

On upload, the backend builds a **footage index** per asset: silences (FFmpeg `silencedetect`), a word-timed transcript (faster-whisper on CPU), shot boundaries (FFmpeg `scdet`), and a one-sentence caption per shot from a vision model. The agent reads this index, which is what lets it act on requests about content ("cut everything before I say 'okay so'") rather than only on timestamps.

The project document now supports multiple video and overlay tracks (schema v2), with per-track lock and sync-lock. In progress on a feature branch: audio tracks and audio-only uploads, and a second export path that draws every frame with a TypeScript compositor in headless Chromium, so the preview and the export can share one drawing implementation.

Out of scope: transitions, speed changes, effects, keyframes, audio mixing controls, user accounts, real-time collaboration, and public hosting. The capability roadmap in `plans/capability-roadmap.md` lists what the agent cannot do yet.

## Why AI helps

The agent turns an intent into a plan over the same operations the UI uses. It reads the footage index, chooses which perception tools to call, converts what it finds into timeline times, and issues validated edits. Without AI, the user still has a full manual editor and the index data, but must locate every pause, filler word, and phrase by hand and perform each cut individually. "Remove the ums and uhs" becomes one request instead of dozens of trims.

The model never touches files or the database directly. It only proposes tool calls, and every call is validated exactly like a request from the UI. We measure the agent against fixed scenarios with known correct results (see Evaluation). All application code is our own, built on standard libraries and frameworks.

## Team and development workflow

One team member built the first editor end to end: the backend API, operations, persistence, agent, and export (sprint 1); the React editor (sprint 2); the footage index and perception tools (sprint 3); make-room dragging and playhead scrubbing; and the multi-track document v2 with its data migration. The other built the agent footage fixes (vision setting, silence and filler tools, Whisper filler handling), the preview proxy and export intermediate media layers, the fix for undone agent edits in the agent panel, and the in-progress compositor and renderer work. Both review each other's merge requests.

We work spec-first. Each feature gets a numbered design spec in `plans/` (problem, technical plan, alternatives, detailed implementation). The spec is tested in a fresh session that has never seen the design discussion, and is revised until someone could build it from the spec alone. Every source directory has an `AGENTS.md` describing its purpose, contents, and invariants, so new sessions and teammates start from written context. Decisions and their reasoning are logged in `DECISIONS.md`, and evaluation results go in `plans/results/`. Shared Docker Compose configuration, pinned dependencies, and API types generated from the backend's OpenAPI schema keep the frontend and backend in sync.

## End-to-end architecture and tools

Flow: upload → probe and analyze (background job) → edit through operations (UI or agent) → saved project document and history → preview from proxies → export job → MP4.

The **project document** is the single source of truth: tracks, clips (asset reference, source in/out, timeline position), and text items, all in integer milliseconds. Media files are never modified. Every change is a typed **operation**: a pure function from document and validated parameters to a new document. The UI and the agent use the same registered operations, and the registry generates both the HTTP request schema and the agent's tool definitions, so a new operation is automatically available to both.

An agent request starts a background job. The agent loop runs tool calls against an in-memory copy of the document; validation errors go back to the model so it can correct itself. Only a run that finishes normally is saved, as one undo group, with an optimistic version check. If the user edited the project during the run, the job fails with a conflict and nothing is saved. Limits: 16 model calls, 6 frame views, 300 seconds per request. The agent does not ask clarifying questions; it picks a reasonable interpretation and states its assumptions.

| Tool group | Tools and meaningful use |
|---|---|
| Edit operations | `add_clip`, `trim_clip`, `split_clip`, `move_clip`, `delete_clip`, `remove_ranges`, `add_text`, `update_text`, `delete_text`. `remove_ranges` cuts many timeline ranges in one step, which is how silences, fillers, and "remove 0:10 to 0:20" are done. |
| Read tools | `get_project`, `get_media_info`, `list_assets` return the current timeline and asset facts. |
| Perception tools | `get_transcript` and `find_in_transcript` return words and phrases with exact timeline times; `get_silences` returns silence ranges; `find_fillers` returns every filler word ("um", "uh", "ah", …) regardless of how Whisper spelled it. |
| Vision (off by default) | `view_frames` sends labeled frames for visual search. It is offered only when `LLM_AGENT_VISION` is enabled for a model that accepts images; the default model is text-only and uses the shot captions instead. |

Perception tools always answer in timeline time, recomputed from the current working document, so their results stay correct after earlier edits in the same request. The full index is never pasted into the prompt; the prompt carries a bounded footage log, and the tools retrieve the rest.

## Database and stack

MySQL holds metadata only: `projects` (document as JSON, version, history head), `assets` (probe facts and storage keys), `project_history` (operations plus document before and after for every edit group, actor user or agent), `asset_analyses` (one row per index layer with status and analyzer version), derived-media records for proxies and intermediates, and `jobs` (agent, export, analyze, and media jobs with status, progress, input, and result). Media files live on local disk behind a storage interface, so moving to S3-compatible storage only changes that module.

Backend: Python 3.12, FastAPI and Pydantic, SQLAlchemy 2.0 (async) with Alembic migrations, FFmpeg and ffprobe invoked as subprocesses, faster-whisper for transcripts, and the OpenAI SDK pointed at NRP. The configured agent model is `qwen3-small`. Frontend: Vite, React, TypeScript (strict), Tailwind with shadcn/ui, TanStack Query for server state, and a small Zustand store for editor state. Tests use pytest against real MySQL and generated FFmpeg clips, Vitest, and Playwright end-to-end flows. Docker Compose runs the stack, and GitLab CI runs lint, type checks, and tests for the backend, frontend, compositor, and renderer. The in-progress renderer is a Node service using Playwright's Chromium, WebCodecs, and FFmpeg for muxing.

## Reliability and security

Every operation validates its input and either applies completely or returns a structured error naming the field and rule. An edit group of several operations is atomic. Saves are conditional on the document version, so the user and the agent can never silently overwrite each other. Undo and redo restore stored snapshots, which also form an audit trail of what the agent changed.

Model output is treated as untrusted input: unknown tools, malformed JSON, and invalid parameters become error results returned to the model, never exceptions. The agent has no file, shell, network, or SQL access; it can only call registered tools. Image tools are never offered to a text-only model. Rendering and analysis run as background jobs, never inside request handlers; interrupted jobs are marked failed on restart, and analysis layers fail independently. Secrets (the NRP API key) stay in a git-ignored `.env` on the server side.

Known limits: there are no user accounts. The editor is a single-user tool meant to run locally, and it would need authentication and per-user project ownership before any public deployment.

## Evaluation and success criteria

**Agent evaluation.** Ten fixed requests run against a fixed starting project with the real model, five runs each, checking the resulting document rather than the exact tool calls. A case passes at 4 of 5 runs or better. The cases cover trims, deletes with ripple, splits, reordering, titles, renaming a title, cutting to a target length, removing a time range, per-clip captions, and one unsupported request ("add a crossfade") that must change nothing and explain why.

**Footage evaluation.** Six requests run against synthetic footage with exact ground truth (a speech clip with known pauses and fillers, and a clip with a visible event), using the real analyzers and model: cut all silences (F1), remove fillers (F2), cut everything before a spoken phrase (F3), delete the shot where an event happens (F4), split exactly when the event starts (F5), and add a title over the first shot (F6).

| Evaluation | Model | Result |
|---|---|---|
| Agent, 10 cases × 5 runs (Dec 1) | `qwen3-small` | **Pass**: every case 5/5 |
| Footage, vision off (Dec 1) | `qwen3-small` | **Pass**: F1, F2, F3, F6 at 5/5; F4 5/5 (not gated without vision); F5 0/5 (not gated) |
| Footage, vision on (Dec 1) | `gemma4-12b` | **Fail** overall: F1–F4 and F6 at 5/5; F5 0/5 (timeouts) |

Silence and filler removal went from 0/5 to 5/5 after the fixes in plan 06. Splitting on the exact frame where something visible starts (F5) remains an open problem. Test suites: on the current feature branch, 434 backend tests, 156 frontend tests, 39 compositor tests, and 16 renderer tests pass. The fixtures are synthetic (text-to-speech speech and generated shots), so these results do not establish accuracy on real recorded footage; replacing them with real recordings and hand-labeled ground truth is the next evaluation step.

## Feasibility and risks

| Risk | Response and status |
|---|---|
| Small models misread time (source vs. timeline time) or skip steps | Prompt rules steer range removals to `remove_ranges` and state the time conversion; both evaluations are re-run after any prompt, tool, or model change. |
| Analyzer imprecision (Whisper word timing around pauses, dropped fillers) | Silences come from the silence layer, not transcript gaps; a disfluent Whisper prompt and a dedicated filler tool. Fixed in plan 06. |
| Visual timing requests (F5) | Known gap. Vision is optional and off by default; the agent states its assumption when captions are not specific enough. |
| Preview and export disagreeing | The compositor path (A2) draws both from one implementation. Its parity check against the FFmpeg export is not yet written, so FFmpeg stays the default export. |
| Cost of large uploads | Measured: 4K60 worst-case intermediates take about 19 minutes and 1.5 GB per source minute. A free-space guard is in place; a faster encoder preset is the recorded follow-up. |

## Schedule and demo

The topic changed on November 11; the schedule below is what actually happened, followed by what remains.

| Dates | Work | Milestone |
|---|---|---|
| Nov 11 | Backend: document, operations, persistence, agent, export (sprint 1). Frontend editor (sprint 2). | Agent model chosen by evaluation (10/10 cases). |
| Nov 12 | Footage index and perception tools (sprint 3); make-room drag; playhead scrubbing; headless export spike. | First footage evaluation (failed F1, F2, F5). |
| Nov 13–16 | Foundations plan for multi-track and one compositor; document v2 and migration (A1). | A1 done; agent evaluation 50/50. |
| Dec 1 | Agent footage fixes (plan 06); proxy and intermediate media (A3); agent panel bug fix. | Footage evaluation passes without vision. |
| Dec 3–4 | Audio tracks, audio-only uploads, compositor package, renderer service (A2); CI fixes. | A2 in review. |
| Remaining | A2 parity check, render measurements, and docs; then merge. | Final submission and demo. |

Demo: upload a talk recording and watch its index build → ask the agent to "cut all the silences" and "remove the ums and uhs" → inspect the cuts on the timeline and undo one agent edit → make a manual trim and add a title → scrub the preview → export and play the MP4. If the model provider is unavailable, we show a labeled recording of the same flow.
