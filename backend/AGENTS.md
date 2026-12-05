# backend/AGENTS.md

Backend-specific guidance. Read the root [AGENTS.md](../AGENTS.md) first; this file adds detail and does not override it.

The backend is a **FastAPI** app that owns the project document, the edit operations, the editing agent, media analysis, and rendering.

## Running it

From the repo root, with `.env` holding `NRP_API_KEY`:

| Task | Command |
|---|---|
| Start API + MySQL (API on http://localhost:8000, docs at `/docs`) | `docker compose up -d --build` |
| Renderer parity check (plans/07-a2 §4.4) | `docker compose up -d renderer && docker compose run --rm backend pytest -m renderer` |
| Render speed / memory (plans/07-a2 §4.5) | `docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend python -m scripts.measure_render [--no-4k] [files...]` |
| Full test suite (unit + MySQL + FFmpeg) | `docker compose run --rm backend make test` |
| Unit tests only, on the host | `cd backend && uv run pytest tests/unit` |
| Lint / types | `docker compose run --rm backend make lint typecheck` |
| Demo: normal editing (sub-goal A) | `docker compose exec -e DEMO_DIR=/data/demo backend make demo-manual` |
| Demo: agentic editing (sub-goal B, real model) | `docker compose exec -e DEMO_DIR=/data/demo backend make demo-agent` |
| Agent evaluation (real model, on the host) | `cd backend && uv run python -m scripts.eval_agent --model qwen3-small --runs 5` |
| Footage evaluation (real analyzers + model, in the container) | `docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/plans:/plans" backend python -m scripts.eval_footage --model gemma4-12b` (fixtures: `scripts/make_eval_fixtures.py`) |

Demo outputs land in `./data/demo/`. Code layout and per-directory notes: each directory under `app/`, `tests/`, `scripts/`, and `alembic/` has its own AGENTS.md.

## Design decisions

| Decision | Choice | Why |
|---|---|---|
| Edit operations | **Written by us**, one pure function each | They are small; existing editors (e.g. OpenCut) are full apps in another stack, not libraries we can call. |
| Project document | **Our own Pydantic models, shaped like [OpenTimelineIO](https://opentimeline.io/)** (tracks → clips/gaps, source ranges) | Simple, typed models for our API and frontend, while keeping a clean path to OTIO export (Premiere, Resolve, Final Cut). |
| Rendering | **FFmpeg directly** (filter graphs), PyAV/ffprobe for metadata; from plan 07 the **renderer service** (`renderer/`, headless Chromium running the shared `compositor/`) behind `EXPORT_RENDERER=compositor` | Full control over trims, overlays, transitions. MoviePy is too slow and hides the filter graph. The compositor path layers tracks, mixes audio and shares its rules with the preview (07 G7, G9). |
| Agent tool interface | **Native function calling** against NRP's OpenAI-compatible API | The agent runs in-process; MCP would add a process and protocol for no gain. |
| MCP | **Later**, as a thin adapter over the operation registry | Only useful if outside agents (Claude Desktop, Claude Code) should edit projects. |
| Time representation | **Integer milliseconds** everywhere in the document and operation params | Exact arithmetic: repeated splits and trims never drift, unlike float seconds. |
| Frame rate | Project output frame rate is configurable: **default 60 fps**, any integer **24–240 fps** | See [Time and frame rate](#time-and-frame-rate). |
| Preview | **Proxy-based**: backend makes browser-friendly proxies on upload; the browser composes the live preview; exports render from originals | Instant, scrub-friendly preview for any source format. See [Preview](#preview-proxy-based-decided). |
| Persistence | **MySQL for metadata** (project document as JSON, assets, history, jobs); **media files on local disk** behind the storage interface | Simplest POC; S3/MinIO later only changes `app/storage/`. See [Persistence and storage](#persistence-and-storage-decided-for-the-poc). |
| Background jobs | **FastAPI background tasks** first; a **message queue** once we scale | Simplest thing that works now. Keep job code behind a small interface so the switch only touches the runner. |

## Tooling and runtime (decided)

| Area | Choice |
|---|---|
| Python / packages | Python 3.12, **uv** (`pyproject.toml` + `uv.lock`) |
| Database access | **SQLAlchemy 2.0, async** sessions, `asyncmy` driver |
| Migrations | **Alembic** |
| Local runtime | **Docker Compose**: `backend` (with FFmpeg) + `mysql:8.4`; media under a mounted `./data` volume |
| LLM client | official **`openai`** SDK with `base_url=NRP_BASE_URL` |
| FFmpeg | `ffmpeg` / `ffprobe` **binaries via `asyncio` subprocess**; command lines built by our own pure compiler |
| Tests | **pytest** + pytest-asyncio; DB tests against **real MySQL** in Docker (never SQLite); FFmpeg tests use clips generated on the fly with `lavfi` (no committed video files) |
| Lint / format / types | **ruff** + **mypy** (strict on `operations/` and `render/`) |

## Testing philosophy

These five rules apply to every backend test.

1. **Keep scenario data local.** Each test builds its own starting project, inputs, and expected result in the test body (or the parametrize table right above it). No shared fixture files or `conftest.py` objects that a test silently depends on; a reader should understand a test without opening another file. Shared *helpers* (builders, assertions) are fine; shared *data* is not.
2. **Prefer table-driven tests.** When cases differ only in data, use one test with `pytest.mark.parametrize` and readable `ids`, e.g. one table of every `trim_clip` validation rule (input → expected error), one table of render-compiler cases (timeline → expected filter graph pieces). Adding a case should mean adding a row.
3. **Avoid primitive obsession.** Don't pass bare ints and strings around where a domain type exists: times are `Ms` (a `NewType` over `int`), ids are `ClipId` / `TrackId` / `AssetId`, and tests write times with helpers like `s(10)` / `ms(16)` rather than `10000`. This applies to production code too; the tests just make it most visible.
4. **Introduce domain-specific assertions.** Assert in editing terms, not dict lookups: e.g. `assert_timeline(doc, "[c1 0s–10s] [gap 10s–15s] [c2 15s–25s]")`, `assert_no_overlaps(doc)`, `assert_rejected(result, op_index=1, field="at", rule="outside_clip")`. Failures should print the timeline in the same readable form.
5. **Use an embedded DSL for scenarios.** Python supports fluent builders, so tests describe projects declaratively, e.g. `project().clip("c1", asset=a(15)).gap(s(5)).clip("c2", asset=a(20)).text("Intro", at=s(0), dur=s(3))`. The same builders set up agent evaluation scenarios and render tests.

The builders, `Ms` helpers, and domain assertions live in `tests/support/` and are themselves tested.

## Time and frame rate

- All times (`timeline_start`, `source_in`, `source_out`, `duration`, `at`, …) are **integer milliseconds**. Never floats, never seconds.
- 1 ms is finer than one frame at any supported rate (≈16.67 ms at 60 fps, ≈4.17 ms at 240 fps), so millisecond times can represent any frame boundary closely enough. They do **not** land exactly on frames: 60 fps frame boundaries are at 0, 17, 33, 50, … ms (rounded).
- **Snapping to frames happens at the edges, not in the document:** the renderer converts milliseconds to frame numbers at the project frame rate (round to nearest), and the UI may snap user drags to frame boundaries. Operations do not need to know about frames.
- The project stores its output `fps` (default 60) and resolution. Sources at other frame rates (24, 30, 59.94, variable) are conformed to the project rate by the renderer.

## Operation catalog

Every operation is a pure function `(document, params) -> document` with a Pydantic params model, registered in one registry. The registry is the single source for both the HTTP API and the agent's tool definitions. See root AGENTS.md rules 2 and 3.

Status: **v1** = first milestone, **v2** = next, **later** = planned, not designed.

The params below are sketches. The exact v1 params, names (time fields end in `_ms`), and validation rules are in [plans/completed/01-sprint-1-backend.md §3](../plans/completed/01-sprint-1-backend.md#3-operations-v1).

### Edit operations (change the document)

| Operation | Params (sketch) | Status | Notes |
|---|---|---|---|
| `add_clip` | `asset_id`, `timeline_start`, optional `source_in`/`source_out`, `make_room` | v1 | Defaults to the full asset. Rejects overlaps unless `make_room=true`, which moves other clips to fit (plan 04). |
| `delete_clip` | `clip_id`, `ripple: bool` | v1 | `ripple=true` shifts later clips left to close the gap. |
| `move_clip` | `clip_id`, `timeline_start`, `make_room` | v1 | Rejects overlaps unless `make_room=true`: dropped on a clip it reorders (its old slot closes), in empty space later clips move by the shortfall (plan 04). |
| `trim_clip` | `clip_id`, optional `source_in`, optional `source_out` | v1 | Must stay within the asset's duration and keep `source_in < source_out`. |
| `split_clip` | `clip_id`, `at` (timeline time) | v1 | Produces two clips; the original id is kept for the left half. |
| `remove_ranges` | `ranges: [{start_ms, end_ms}]`, `ripple` (default true) | v1 (sprint 3) | Cuts many timeline ranges in one step (silences, fillers, sections). See plans/03 §4.14. |
| `add_text` | `text`, `timeline_start`, `duration`, `style` (font size, color, position preset), `track_id?` | v1 | Text lives on an overlay track (default: the topmost). |
| `update_text` | `text_id`, any of the `add_text` fields | v1 | |
| `delete_text` | `text_id` | v1 | |
| `add_track` / `delete_track` / `update_track` / `move_track` | `kind` (video/audio/overlay), `name`, `index`, `sync_lock` / `track_id`, `force` / `name`, `locked`, `sync_lock` / `index` | **A1, A2 (done)** | [plans/07-a1](../plans/completed/07-a1-document-v2.md); audio tracks [plans/07-a2](../plans/completed/07-a2-compositor-renderer.md) §2.1 (clips on them play only their sound; `add_clip`/`move_clip` check track kind; they ripple like video tracks). HTTP only; hidden from the agent until A5. |
| `set_speed` | `clip_id`, `factor` | v2 | Changes the clip's timeline duration; audio pitch handling to be decided. |
| `set_volume` | `clip_id`, `gain` (0 = mute) | v2 | |
| `fade` | `clip_id`, `in_duration`, `out_duration` | v2 | Video and/or audio. |
| `add_transition` | `left_clip_id`, `right_clip_id`, `kind` (crossfade), `duration` | v2 | Clips must be adjacent on the same track. |
| `transform_clip` | `clip_id`, crop / scale / position | v2 | |
| `detach_audio` | `clip_id` | v2 | Splits a clip's audio onto an audio track as a linked clip. |
| `add_audio` | `asset_id`, `track_id`, `timeline_start` | superseded | Done as `add_clip(track_id=<audio track>)` (plans/07-a2); audio-only uploads are accepted. |
| Color, filters, keyframes, picture-in-picture | | later | |

### Read-only tools (agent context, no document change)

| Tool | Returns | Status |
|---|---|---|
| `get_project` | Current timeline: tracks, clips, text, durations | v1 |
| `get_media_info` | Asset duration, resolution, frame rate, has-audio | v1 |
| `list_assets` | Assets in the project's media library | v1 |

### Footage index and perception tools (sprint 3, implemented)

Analysis runs **once per asset, on upload**, as a background `analyze` job that builds the **footage index**: silences (FFmpeg `silencedetect`), a word-timed transcript (faster-whisper `small` on CPU; NRP has no speech-to-text), shots (FFmpeg `scdet`, 1-10 s), and one caption per shot (vision model `LLM_VISION_MODEL`). Each layer is a row in `asset_analyses` with its own status. Design: [plans/completed/03-sprint-3-footage-index.md](../plans/completed/03-sprint-3-footage-index.md).

The agent sees the index **in timeline time** (never source time): a footage log in its prompt, plus perception tools that never change the document:

| Tool | Returns |
|---|---|
| `get_transcript(start_ms, end_ms)` | Words with exact timeline times |
| `find_in_transcript(query)` | Where a phrase is said |
| `get_silences(start_ms?, end_ms?, min_ms=500)` | Silent ranges, clamped to the range |
| `find_fillers()` | Every filler word (um, uh, ah, er, hmm, any spelling) |
| `view_frames(start_ms, end_ms, count)` | Labeled frames as images, for coarse-to-fine visual search (at most 6 calls per request). **Only with `LLM_AGENT_VISION=true`** |

"Cut the silences" = the SILENCE ranges (footage log or `get_silences`) → one `remove_ranges` call. "Remove the fillers" = `find_fillers` → one `remove_ranges` call. "Cut where I say X" = `find_in_transcript` → `remove_ranges`. Captions-from-transcript is an agent behavior on top of the transcript, not a new operation.

### Not operations

- **Undo / redo**: replaying operation history, handled by the project service.
- **Import / upload media**: creates an asset in storage and the library; placing it on the timeline is `add_clip`.
- **Export / render**: a background job over the document (see Rendering).

## Rules for operations

- **Pure and deterministic.** No I/O, no FFmpeg, no database, no LLM. Anything they need from media (like an asset's duration) is passed in or read from the document.
- **Validate, then apply.** Invalid params return a structured error that says what's wrong, so the agent can read it and retry. Never partially apply.
- **Stable ids.** Clips, tracks, and text items have ids that survive other edits, so the agent and UI can refer to them.
- **One module per operation** in `app/operations/`, each with its own tests covering the happy path and every validation rule.
- **Write docstrings for the agent.** An operation's description and param descriptions become the LLM tool definition, so make them clear and precise.

## Agent

- Lives in `app/agent/`. Gets the current project (`get_project`) and the user's request, then calls registered tools.
- Each request applies its edits as **one undoable group**.
- Every tool call is validated exactly like an HTTP request. Model output is untrusted input.
- The LLM client sits behind a small interface (provider and model configurable). Tests use a fake client; no tests hit the network.

## Rendering

- `app/render/` compiles the document into FFmpeg arguments with a **pure** compiler (unit-testable without FFmpeg), then a job runner executes it. The compiler renders the main track plus overlay text and rejects clips on upper video tracks or audio tracks (`render_invalid`).
- **Compositor path (plans/07-a2, behind a setting):** with `EXPORT_RENDERER=compositor` the export job sends the document, each used asset's **intermediate** facts and URLs, and an upload URL to the renderer service (`RENDERER_URL`), polls it, and receives the MP4 on `PUT /internal/exports/{job}/output`. It fails fast with `media_not_ready` / `media_failed` unless every used intermediate is ready (DECISIONS 016), and refuses projects over `RENDER_MAX_DURATION_MS` (10 min; DECISIONS 020). Settings: `EXPORT_RENDERER` (`ffmpeg` default; A5 flips it), `RENDERER_URL`, `BACKEND_INTERNAL_URL` (how the renderer reaches the backend), `RENDER_POLL_INTERVAL_S`, `RENDER_BUSY_WAIT_S`, `RENDER_MAX_DURATION_MS`. Parity with the FFmpeg compiler and measurements: [plans/results/07-a2-compositor-renderer-2026-12-04.md](../plans/results/07-a2-compositor-renderer-2026-12-04.md).
- Renders run in the background with pollable status, never inside a request handler. They start as FastAPI background tasks; job submission and status go through a small job interface so a message queue can replace it later without changing callers.
- Preview renders (low resolution, fast) and final exports use the same compiler with different settings.

## Preview: proxy-based (decided)

How the user sees the edited timeline while editing, before exporting. We considered three options and chose **C**.

| Option | How it works | Pros | Cons |
|---|---|---|---|
| **A. Browser plays sources** | Frontend plays original files with `<video>` elements, jumping between clips per the timeline; text drawn as DOM/canvas overlays. | Instant feedback, scrubbing, no server cost. | Browsers can't play many codecs (HEVC, ProRes, some MKV); large 4K files are heavy to stream; preview can differ from the FFmpeg export (fonts, transitions). |
| **B. Backend renders previews** | After each edit, render a low-resolution version of the whole timeline with FFmpeg and play that. | Preview matches the export exactly; simple frontend. | Seconds of delay per edit; server CPU per edit; poor scrubbing; gets worse as projects get longer. |
| **C. Hybrid with proxies (chosen)** | On upload, the backend generates a **proxy** per asset (low-res H.264/MP4, frequent keyframes for scrubbing), plus thumbnails and an audio waveform. The browser composes the live preview from proxies (A's approach, on files it can always play). Exports render from originals with FFmpeg. | Instant, scrub-friendly preview; every source format works; proxy generation is one background job per upload, not per edit. This is how professional editors work. | Preview can still differ slightly from the export for complex effects; mitigate with an optional "render exact preview" of a range (B's approach) later. |

What this means for the backend:

- **On upload**, the asset is probed (ffprobe), then a `media` job (plan 07-a3) generates a **proxy** (≤ 540p H.264/AAC MP4, 0.5 s keyframes; since v2 (plans/07-a4-0) constant rate from source time 0 without B-frames, frame-for-frame aligned with the intermediate) and an **intermediate** for exports (full-resolution CFR H.264 + WAV). Thumbnails and a waveform come later. All outputs go through the storage interface; existing assets are backfilled at startup.
- Assets expose their **proxy status** (pending / ready / failed) so the frontend knows when an asset can be previewed, and once the v2 proxy is ready, `preview_facts` (the compositor's `AssetFacts`: rate, frame count, the intermediate's size, has video/audio) so the A4 preview needn't wait for the intermediate. Outdated layers (older `VERSIONS`) are rebuilt at startup. An asset can be placed on the timeline before its proxy is ready.
- **Exports never render from proxies.** Today they render from the original files with FFmpeg; from step A2 they render from the intermediates (G8).
- The backend does **not** render per-edit previews. An exact "render this range" preview (option B) may be added later for complex effects.

Rollout: v1 previews a single video track by switching between proxy clips in one player, with text as DOM overlays. Multi-track compositing (canvas / WebCodecs) comes with v2 transitions and transforms.

## Persistence and storage (decided for the POC)

**Metadata in MySQL, media files in storage.** Video files are never stored in MySQL: FFmpeg needs real files, the preview needs HTTP range requests for scrubbing, and large blobs bloat the database and hit `max_allowed_packet` limits.

### Media files

- Stored on **local disk** through the storage interface (`app/storage/`), under a data directory mounted as a Docker volume, e.g. `media/{asset_id}/original.<ext>`, `media/{asset_id}/proxy.mp4`, `media/{asset_id}/thumbs/`, `exports/{job_id}.mp4`.
- MySQL stores **storage keys** (relative keys like `media/{asset_id}/proxy.mp4`), never absolute paths.
- Files are served with range-request support (FastAPI `FileResponse`) so the browser can seek proxies.
- **Later:** an S3-compatible storage implementation (S3, R2, or MinIO). Only `app/storage/` changes.

### MySQL tables

| Table | Columns (sketch) |
|---|---|
| `projects` | `id`, `name`, `document` (JSON, includes settings: width, height, fps), `version`, `history_head`, timestamps |
| `assets` | `id`, `project_id`, `original_filename`, `original_key`, `size_bytes`, `duration_ms`, `width`, `height`, `fps_num`/`fps_den`, `has_audio`, `has_video` (false for audio-only uploads, A2), `created_at` (derived media status in `asset_media`) |
| `project_history` | `id`, `project_id`, `seq`, `actor` (user / agent), `agent_job_id`, `operations` (JSON), `document_before` (JSON), `document_after` (JSON), `created_at` |
| `asset_analyses` | `asset_id`, `layer` (silences / transcript / shots / captions), `status` (pending / running / ready / failed / skipped), `analyzer_version`, `data` (JSON, source ms), `error`, `updated_at` (sprint 3) |
| `asset_media` | `asset_id`, `layer` (proxy / intermediate), `status` (pending / running / ready / failed), `version`, `data` (JSON: storage keys, size, frame count), `error`, `updated_at` (plan 07-a3) |
| `jobs` | `id`, `project_id`, `kind` (agent / export / analyze / media), `status` (queued / running / succeeded / failed), `progress`, `input`, `result`, `error`, `output_key`, timestamps |

Exact column types and the save / undo / redo algorithms are in [plans/completed/01-sprint-1-backend.md](../plans/completed/01-sprint-1-backend.md#4-persistence).

### Rules

- **The project document is one JSON column**, not normalized tables. Saving a project = load document → apply operation(s) → save document. Operations never touch the database.
- **Optimistic concurrency:** every save is conditional on `version` (`UPDATE … WHERE id = ? AND version = ?`, then increment). On conflict, reload and retry or report the conflict; never silently overwrite. This matters because the user and the agent can edit the same project at the same time.
- **Undo/redo via snapshots:** each group of operations (one user action, or one agent request) writes a `project_history` row with the document before and after. Undo restores `document_before` of the current head; redo restores `document_after` of the next row; a new edit discards the redo branch. No inverse operations needed. The same rows are the audit trail of what the agent did.
- **Jobs are persisted in MySQL** even while they run as FastAPI background tasks, so status survives restarts and the frontend can poll it. When we add a message queue, the queue runs jobs and this table remains the status record.

## Sprint 1 scope (decided)

The full implementable design (schemas, every operation's params and rules, endpoints, renderer, tests, acceptance criteria) is [plans/completed/01-sprint-1-backend.md](../plans/completed/01-sprint-1-backend.md). This section summarizes the decisions.

Goal: edit videos **normally** (operations through the API) and **agentically** (natural language through the agent), and get an **exported MP4** out. Backend only; the frontend is designed next sprint. No proxies, thumbnails, or waveforms yet; every flow must be drivable from a script or API client.

### Timeline shape

- Every project has exactly **one video track and one text track**. No `add_track` / `delete_track` in sprint 1. *(Superseded by document v2, plans/07-a1: any number of video and overlay tracks; the old FFmpeg compiler still renders only the main track plus all overlay text.)*
- The document still holds a **list of tracks with a `kind`** (`video`, `text`, later `audio`), and the renderer is structured as a per-track-kind stage plus a final compose step, so separate audio tracks and layered video (expected to be needed for a competitive product) are additive changes.
- Clips play in sequence; gaps render as black video and silence.
- A source whose resolution or aspect ratio differs from the project is **scaled to fit and letterboxed/pillarboxed** (never cropped).
- A source with no audio contributes **silence** for its duration.

### Media input and export defaults

- Uploads are streamed to disk and validated by ffprobe metadata in the request. Files need a video or audio stream. `GET /upload-rules` publishes the configured limit (default 2 GiB) and example formats, and unsupported-media responses include a reason code. *(Since plans/07-a2: audio-only files too (music, voice-over): 0×0, `has_video: false`, an `.m4a` proxy and a WAV-only intermediate, no shots/captions; they may only go on audio tracks.)*
- Projects: **1920×1080** default (even sizes up to 3840×2160), **60 fps** default, any integer **24–240 fps** allowed, capped at `width × height × fps ≤ 1920 × 1080 × 240`; fixed after creation in sprint 1.
- Export: **MP4, H.264** (`libx264 -preset medium -crf 20`, `yuv420p`) **+ AAC** 192 kbps stereo 48 kHz, `+faststart`.
- Text: FFmpeg `drawtext` with one bundled font (Inter); style = size, color, position preset (top/center/bottom), optional background box.
- Concurrency: at most **1 export**, **2 agent jobs**, **1 analyze job**, and **1 media job** (plan 07-a3) at once; others wait as `queued`. The renderer service renders one export at a time (409 `busy`, retried by the job).
- Whisper's model (~460 MB for `small`) downloads on the first transcription into the `whisper-models` Docker volume and is reused after that.
- Exports are kept until the project is deleted.

### Normal editing API

- **All edits:** `POST /projects/{id}/operations` with `{ "base_version": N, "operations": [{ "op": "<name>", "params": {...} }, ...] }`.
  - The whole list is applied atomically as **one undo group** (one `project_history` row).
  - Response: new document, new version, and ids created by the group.
  - Stale `base_version` → **409 Conflict** with the current version; nothing applied. No auto-merge.
  - A failing operation → error identifying the operation's index, name, and the field/rule that failed; nothing applied.
  - The request body is a discriminated union over registered operations, generated from the registry (same source as the agent's tools).
- **Non-edit resources are plain REST:** create/get projects, upload assets, undo/redo, start an export, get job status, download output.
- **Ids are server-generated UUIDs.** Assumption (not yet confirmed): operations in a group cannot refer to items created earlier in the same group.

### Agentic editing

- `POST /projects/{id}/agent` with `{ "base_version": N, "prompt": "..." }` **starts a background job** (`jobs.kind = agent`) and returns its job id immediately; the client polls `GET /jobs/{id}`. The finished job holds the agent's reply, the operations applied, and the new version (or the failure reason). Reason: one LLM call on NRP takes ~10–25 s, so multi-step requests can exceed comfortable HTTP timeouts. Streaming progress can be layered on jobs later.
- **Stateless**: no conversation memory in sprint 1.
- **Apply immediately:** the agent loop runs tool calls against an **in-memory copy** of the document. Validation errors are returned to the model so it can correct itself.
- **All or nothing:** only a normally finished run is saved, as **one undo group** (`actor = agent`), with the `version` check. Users reject an agent edit with undo.
- **Limits:** at most **16 LLM calls** per request (10 in sprint 1), **6 `view_frames` calls**, and a **300 s** overall timeout (180 s in sprint 1). Hitting either, or an LLM error, saves nothing and reports why and what was attempted.
- The agent starts from the document at `base_version` (stale on submit → 409 immediately). Project changed during the run → the job **fails with a conflict** and saves nothing; the agent is not re-run automatically.
- **No clarifying questions:** the agent picks a reasonable interpretation and states its assumptions in its reply. Unsupported requests change nothing and say why.
- **Plan mode (plan 09, implemented 2026-12-05):** `mode: "propose"` runs the same loop but saves nothing; the job result is a proposal (`kind: "proposal"`, base version, operations with `created_ids`, before/after documents; no `version`). `POST /jobs/{id}/apply` replays it with the recorded ids as one agent undo group (idempotent; 409 `version_conflict` once stale, never rebased). `revise: {previous_job_id}` makes a follow-up proposal on the latest document with the previous request, reply, operations and feedback in the prompt; the agent stays stateless. Normal (`apply`, the default) is unchanged except that results gain `kind: "applied"`.
- Still open after the POC: conversation threads, partial accept (plan 09 O1), rebasing stale proposals (O5).

### Model

- Configured with `LLM_AGENT_MODEL` (never hard-coded). `LLM_AGENT_VISION` (default `false`) says whether that model accepts images; only then does the agent get frames and `view_frames` (plan 06). Set both together when switching models. **Starting default: `qwen3-small`** (Qwen3.8-27B on NRP). Fallback candidates: `minimax-m2`, `agents` (currently Kimi K2.7).
- Basis (probe on 2026-11-11, one multi-step request, "remove everything between 0:10 and 0:20"): `qwen3-small`, `minimax-m2`, `agents`, and `kimi` planned both splits in the first turn; `gpt-oss`, `qwen3`, `deepseek-v4-flash` made one split per turn; `glm-5` timed out. `qwen3-small` was among the fastest correct planners (~13 s) and explained its plan.
- **Chosen: `qwen3-small`** (evaluation 2026-11-11, 5 runs per case). Both `qwen3-small` and `minimax-m2` passed all 10 cases 5/5; `qwen3-small` was about twice as fast (median 2–20 s per request vs 6–35 s). `minimax-m2` is the fallback. Reports: [plans/results/agent-eval-2026-11-11-qwen3-small.md](../plans/results/agent-eval-2026-11-11-qwen3-small.md), [plans/results/agent-eval-2026-11-11-minimax-m2.md](../plans/results/agent-eval-2026-11-11-minimax-m2.md). Re-run `make eval-agent` (on the host: `uv run python -m scripts.eval_agent --model <name>`) after any prompt, tool, or model change.
- Prefer concrete model names over NRP's aliases (`agents`, `general`), which can be repointed to a different model without notice.

### Agent evaluation set

A manual script (`make eval-agent`) runs each request against a fixed starting project using the real NRP model, and checks the **resulting document** (not the exact tool calls). Not run in CI (costs money, nondeterministic). **Pass bar: each case succeeds in at least 4 of 5 runs.**

1. "Trim the first 5 seconds off the video"
2. "Delete the second clip and close the gap"
3. "Split the clip at 0:12"
4. "Move the last clip to the beginning"
5. "Add a title that says 'Intro' for the first 3 seconds"
6. "Change the title text to 'Welcome'"
7. "Make the whole video 30 seconds long by cutting from the end"
8. "Remove everything between 0:10 and 0:20"
9. "Add captions 'Part 1' and 'Part 2' at the start of each clip"
10. "Add a crossfade" (unsupported): must change nothing and explain why

## Open questions

- **User accounts.** POC default: none (single user, no auth). Revisit before anything is deployed publicly.
- **History retention.** POC default: keep all snapshots. Later: cap to the last N groups per project or prune old snapshots.
