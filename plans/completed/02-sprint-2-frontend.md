# Sprint 2: Frontend editor

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-run |
| reviewed_revision | not-recorded |
| review_evidence | Explicitly skipped in the implementation/status notes below. |
| blocked_by | none |
| next_action | none; retain any accepted limitations documented below. |

Status: **implemented** (2026-11-11) with the §11 defaults; those decisions remain open in [open-decisions.md](../open-decisions.md). Differences between this plan and the build are listed in [§12](#12-implementation-notes).

Context: [AGENTS.md](../../AGENTS.md), [backend/AGENTS.md](../../backend/AGENTS.md), and the implemented backend in [01-sprint-1-backend.md](01-sprint-1-backend.md). The backend is the source of truth for every edit; this plan adds no edit logic to the client.

## 1. Goal

A browser editor that feels like a normal video editor and drives the sprint 1 backend:

- **Normal editing:** create and open projects, upload media, arrange and edit clips and text on a timeline, preview the result, undo/redo, export and download.
- **Agentic editing:** an agent panel where the user types a request, watches it run, reads the agent's summary, and can undo the whole agent edit in one click.

Requirements from the brief: **clean, modular, built on shadcn/ui.**

### Non-goals

Proxies, thumbnails, and waveforms (backend work, see §9); multi-track or audio-track UI (backend is fixed at one video + one text track); real-time collaboration; auth; mobile layouts (desktop ≥ 1280 px only); visual effects UI for v2 operations.

## 2. Principles

1. **The server owns the document.** The client never re-implements an operation. Every edit is `POST /projects/{id}/operations` with `base_version`; the response replaces the cached document. Interactions (drag, trim) show a local *preview* of the change and commit one operation group on release.
2. **One edit path in the client too.** All edits go through a single `useEditProject()` mutation. Components describe *what* to do (`commit([op("move_clip", …)])`), never *how* to send it.
3. **Server state and UI state are separate.** TanStack Query holds server data (project, assets, jobs, history). A small Zustand store holds editor UI state (selection, playhead, zoom, drag preview). Nothing is duplicated between them.
4. **Types come from the backend.** API types are generated from the FastAPI OpenAPI schema. No hand-written copies of backend models.
5. **Features are vertical slices.** Each feature folder owns its components, hooks, and logic, and exposes a small public `index.ts`. Features never import each other's internals.
6. **Pure logic is separated from React.** Timeline geometry, snapping, time formatting, and the preview scheduler are plain TypeScript modules with unit tests.

## 3. Stack

| Concern | Choice | Why |
|---|---|---|
| Build | **Vite** + **React 19** + **TypeScript** (strict, `noUncheckedIndexedAccess`) | Agreed stack |
| UI | **shadcn/ui** (Radix primitives) + **Tailwind CSS v4**, `lucide-react` icons | Agreed; components live in our repo and stay editable |
| Server state | **TanStack Query v5** | Caching, polling for jobs, mutation lifecycle, cache invalidation |
| UI state | **Zustand** (one editor store, sliced) | Small, selector-based, no provider nesting |
| API client | **openapi-typescript** + **openapi-fetch** | Generated, fully typed requests from `/openapi.json`; tiny runtime |
| Routing | **React Router v7** (library mode) | Two routes; no need for more |
| Forms | **react-hook-form** + **zod** (shadcn `Form`) | Inspector and dialogs |
| Notifications | shadcn **Sonner** | Errors, conflicts, job completion |
| Tests | **Vitest** + **Testing Library** + **MSW**; **Playwright** for e2e | Unit/component tests without a server; one real end-to-end flow |
| Quality | ESLint (typescript-eslint strict, react-hooks, import boundaries) + Prettier + `tsc --noEmit` | |

No timeline or video-editor library: the timeline is a focused custom component (§6.3), which keeps it aligned with our document model and keeps the bundle small.

## 4. Screens and layout

**`/`: Projects.** Card grid of projects (name, last updated), "New project" dialog (name, resolution preset 1080p/720p/vertical 1080×1920, fps 24/30/60/120), delete with confirm.

**`/projects/:id`: Editor.** shadcn `ResizablePanelGroup`:

```
┌───────────────────────────── Top bar ─────────────────────────────┐
│ ← Projects   Project name   v12   [Undo] [Redo]        [Export]   │
├──────────────┬──────────────────────────────┬─────────────────────┤
│ Media        │                              │ Inspector │ Agent   │
│ library      │          Preview             │ (tabs)              │
│ (upload,     │       (16:9 / 9:16 stage)    │                     │
│  assets)     │   transport: ⏮ ▶ ⏭  00:12.4  │                     │
├──────────────┴──────────────────────────────┴─────────────────────┤
│ Timeline toolbar: split · delete · ripple · snap · zoom           │
│ Ruler                                                             │
│ Text track   [Intro]            [Part 2]                          │
│ Video track  [clip a1 ][clip a2      ]   [clip a3 ]               │
└───────────────────────────────────────────────────────────────────┘
```

Dark theme by default (editor convention), light theme supported through shadcn CSS variables.

## 5. Code structure

```
frontend/
  src/
    app/                  # entry, providers (QueryClient, Router, Toaster, Theme), routes, error boundary
    shared/
      api/                # generated schema.d.ts, client.ts (openapi-fetch + error normalization), query keys
      ui/                 # shadcn components (generated by the CLI; not hand-edited)
      lib/                # time.ts (Ms, formatting, frame snapping), cn(), keyboard helpers
      hooks/              # useHotkeys, useResizeObserver, useAnimationFrame
    features/
      projects/           # list page, create/delete dialogs, project queries
      editor/             # EditorPage shell, layout, top bar, editor store (Zustand), useEditProject()
      library/            # upload dropzone with progress, asset list, drag-to-timeline source
      timeline/           # ruler, tracks, clip/text items, playhead, interactions, geometry + snapping
      preview/            # stage, playback engine, text overlay, transport controls
      inspector/          # clip and text property forms
      agent/              # prompt box, job progress, reply + applied operations, "undo agent edit"
      history/            # undo/redo commands, history popover (user vs agent groups)
      export/             # export dialog, progress, download
  e2e/                    # Playwright specs
```

Rules (enforced with `eslint-plugin-boundaries` or `import/no-restricted-paths`):
- `shared/` imports nothing from `features/` or `app/`.
- A feature imports other features only through their `index.ts`.
- Only `shared/api` talks to the network.
- Each feature directory gets an `AGENTS.md` + `CLAUDE.md` shim (the elephant), like the backend.

## 6. Feature design

### 6.1 API layer (`shared/api`)

- `npm run gen:api` runs `openapi-typescript http://localhost:8000/openapi.json -o src/shared/api/schema.d.ts`; the generated file is committed and regenerated whenever backend schemas change (CI checks it is up to date).
- `client.ts` wraps openapi-fetch and turns every non-2xx body into a typed `ApiError { status, code, message, details }`, matching the backend's `{"error": {...}}` shape.
- Query keys live in one `queryKeys.ts`: `projects()`, `project(id)`, `assets(projectId)`, `history(projectId)`, `job(id)`, `jobs(projectId)`.
- Vite dev server proxies `/api/*` to `http://localhost:8000/*`, so there is no CORS setup.

### 6.2 Editing (`features/editor`)

`useEditProject(projectId)` is the only way to edit:

```ts
const { commit, isPending } = useEditProject(projectId);
commit([op("split_clip", { clip_id, at_ms })]);
```

- Sends `{ base_version: cachedProject.version, operations }`.
- On success: writes the returned document and version into the `project(id)` cache (no refetch), invalidates `history(id)`, and reselects ids from `results[].created_ids` when useful (e.g. select the right half after a split).
- On `409 version_conflict`: refetch the project, toast "Project changed elsewhere; your last edit was not applied."
- On `422 operation_invalid`: toast the backend message; for drags, the preview snaps back.
- Edits are serialized (a queue of one) so two quick edits never race on the same `base_version`.
- `op()` is a typed helper over the generated union, so `op("split_clip", { at: 1 })` fails to compile.

Undo/redo call `/undo` and `/redo` with the same conflict handling; `⌘Z` / `⇧⌘Z`.

### 6.3 Timeline (`features/timeline`)

**Geometry (pure, unit-tested):** `msToPx(ms, zoom)`, `pxToMs`, frame snapping at project fps, snap targets (clip edges, text edges, playhead, 0) within an 8 px threshold, and hit-testing for trim handles.

**Rendering:** tracks are absolutely positioned rows; each clip/text item is a positioned `div` (colour per asset, label = filename, source range on hover). Gaps are empty space. The ruler adapts its tick spacing to zoom. A virtualized render (only items in view) keeps long projects fast.

**Interactions (pointer events, no DnD library):**

| Gesture | Commits |
|---|---|
| Click item | select (store only) |
| Drag clip body | `move_clip` (`insert: false`); hold **Alt** for `insert: true` (shows an insertion marker) |
| Drag clip left/right edge | `trim_clip` (`source_in_ms` / `source_out_ms`); hold **Shift** for `ripple: true` |
| Drag text body / edges | `update_text` (`timeline_start_ms` / `duration_ms`) |
| `S` or toolbar Split | `split_clip` at the playhead (selected clip, or the clip under the playhead) |
| `Delete` / `⇧Delete` | `delete_clip` / `delete_clip` with `ripple: true`; `delete_text` for text |
| Drop asset from library | `add_clip` at the drop time (snapped) |
| `T` or toolbar Add text | `add_text` at the playhead, 3 s, default style |
| Click ruler / drag playhead | move playhead (store only) |

During a drag, the item renders from a `dragPreview` in the store; the server document is untouched until release. Overlap is not pre-validated on the client (the server is authoritative); a rejected drop snaps back with the server's message.

### 6.4 Preview (`features/preview`)

Sprint 1 has no proxies, so the preview plays **original files** from `GET /assets/{id}/file` (range requests supported). This works for browser-playable sources (H.264/AAC MP4, WebM); see §9 for the proxy follow-up.

**Playback engine (pure scheduler + thin React wrapper):**
- A master clock (`requestAnimationFrame`, `performance.now()`) owns `currentMs`.
- `scheduleAt(document, ms)` → `{ clip, sourceMs } | gap` and the next clip boundary (pure, unit-tested).
- **Two `<video>` elements, double-buffered:** the active one plays; the standby one is preloaded and seeked to the next clip's `source_in_ms`. At the boundary they swap. Gaps show black and silence.
- Drift correction: if the active video's `currentTime` drifts > 1 frame from the clock, re-seek.
- Scrubbing (paused): seek the active element directly; throttled to one seek per animation frame.

**Stage:** a fixed-aspect box at project resolution, scaled to fit; letterboxing matches the export (`object-fit: contain` on black).

**Text overlay:** DOM elements positioned like the renderer (top 8 %, centre, bottom 92 %), font size scaled by `stageHeight / projectHeight`, DejaVu Sans loaded as a web font so preview and export match.

**Transport:** play/pause (`Space`), frame step (`←`/`→`), jump to start/end (`Home`/`End`), current time `mm:ss.SSS`.

### 6.5 Media library (`features/library`)

- Dropzone + file picker; uploads use `XMLHttpRequest` for progress events (fetch has no upload progress); multiple uploads in parallel (limit 3).
- Errors map to messages: `413` too large, `415` "no video stream".
- Asset rows: filename, duration, resolution, fps, audio badge. Drag an asset onto the timeline (HTML5 drag source → timeline drop target) or click "Add to timeline" (`add_clip` appended).

### 6.6 Inspector (`features/inspector`)

Context-sensitive form for the selection, built with shadcn `Form` + zod:
- **Clip:** read-only source/asset facts; editable in/out (`trim_clip`, ripple toggle); timeline start (`move_clip`).
- **Text:** content (textarea, 200 chars / 3 lines), start, duration, font size slider, colour picker, position toggle group, background switch → `update_text`.
- Time fields accept `mm:ss.SSS` or seconds and show frame-snapped values.
- Commit on blur/Enter, not on each keystroke (one undo group per change).

### 6.7 Agent panel (`features/agent`)

- Prompt textarea + Send (`⌘Enter`); example prompt chips ("Trim the first 5 seconds", "Remove 0:10–0:20", "Add a title…").
- Submit → `POST /agent` with the current version → poll `GET /jobs/{id}` (TanStack Query `refetchInterval` 1 s while `queued`/`running`).
- While running: status line with elapsed time and a soft lock: the timeline shows a banner "Agent is editing… manual edits now will make the agent's edit fail" (the backend rejects the agent save on conflict).
- On success: refetch the project and history; show the agent's reply, a compact list of applied operations (human-readable: "Split clip at 0:10", "Deleted clip (ripple)"), and **Undo agent edit** (one `/undo`, enabled only while that group is still the latest).
- On failure: show the error code in plain language (`timeout`, `step_limit`, `version_conflict`, `llm_error`) with a Retry button.
- The conversation list is client-side only for this sprint (requests are stateless on the server).

### 6.8 Export (`features/export`)

Dialog → `POST /exports` → progress bar from `job.progress` → "Download" (`/jobs/{id}/output`). Recent exports for the project from `GET /projects/{id}/jobs`. Empty project → disabled button with a tooltip.

### 6.9 History (`features/history`)

Popover listing history groups (`GET /history`): actor badge (You / Agent), summary of operations, time; applied vs undone styling. Undo/redo buttons in the top bar reflect availability.

## 7. Cross-cutting

- **Loading and errors:** route-level error boundary; skeletons for lists; every mutation error surfaces as a toast with the backend `message`.
- **Accessibility:** all actions reachable by keyboard; timeline items are focusable buttons with `aria-label` ("Clip second.mp4, 0:10 to 0:25"); shortcuts listed in a `?` dialog.
- **Performance:** selectors on the Zustand store so the playhead's per-frame updates re-render only the playhead and preview; timeline items are memoized; no per-frame React state for the clock (ref + rAF).
- **Config:** `VITE_API_BASE` (default `/api`).

## 8. Testing

Same five rules as the backend testing philosophy (local scenario data, table-driven, domain types, domain assertions, an embedded DSL).

| Layer | Tool | Covers |
|---|---|---|
| Pure logic | Vitest | time formatting/parsing, frame snapping, timeline geometry and snap targets, preview scheduler (`scheduleAt`, boundaries), operation summaries |
| Components | Vitest + Testing Library + MSW | timeline gestures commit the right operation group; conflict and validation toasts; agent panel lifecycle with a mocked job; upload errors; inspector commits on blur |
| End to end | Playwright against `docker compose` | upload a clip → split → delete with ripple → undo → export and download; agent flow with the real backend but a stubbed LLM is out of scope, so the agent e2e runs only when `NRP_API_KEY` is set |

Test DSL: a `documentBuilder()` mirroring the backend's `project().clip().gap().text()` to build API fixtures, plus assertions such as `expectCommitted(ops).toEqual([op("move_clip", …)])`.

## 9. Backend dependencies

| Need | Sprint 2 approach | Follow-up |
|---|---|---|
| Browser-playable preview for any codec (HEVC, ProRes, MKV) | Originals only; show "Preview unavailable for this format" per clip | Proxy generation on upload (decided design, backend/AGENTS.md "Preview"), probably sprint 3 |
| Timeline thumbnails / waveforms | Coloured blocks with filenames | Backend thumbnail + waveform jobs |
| Agent progress detail | Status + elapsed time | Optional streaming (SSE) of agent steps |
| Rename project | Not supported | Small `PATCH /projects/{id}` |

No backend change is required to start this sprint.

## 10. Milestones and acceptance criteria

| # | Milestone | Done when |
|---|---|---|
| F1 | Scaffold: Vite, TS strict, Tailwind v4, shadcn init (dark theme), ESLint boundaries, Vitest, generated API client, dev proxy, `frontend` service in docker-compose | `npm run check` (lint, types, tests) passes; app loads and `/health` shows "connected" |
| F2 | Projects page | create, open, delete projects against the real backend |
| F3 | Editor shell + library | resizable layout; upload with progress; asset list; errors for 413/415 |
| F4 | Timeline (render + all gestures in §6.3) + inspector | every v1 operation can be performed with mouse or keyboard; conflicts and rejections handled |
| F5 | Preview engine + transport | gapless playback across clips and gaps, scrubbing, text overlay matching export positions |
| F6 | Undo/redo, history, export | full manual flow ends in a downloaded MP4 |
| F7 | Agent panel | agent request → summary → one-click undo; failure states shown |
| F8 | Polish + e2e | shortcuts dialog, a11y pass, Playwright flow green, every feature folder has AGENTS.md |

**Sprint done when:** a user can build an edit with the mouse, refine it with the agent, undo the agent's change, and export, all without touching the API directly; `npm run check` and the Playwright flow pass.

## 11. Decisions to confirm

| # | Proposal | Alternative |
|---|---|---|
| D1 | Preview plays original files this sprint; proxies follow in a backend sprint | Build proxies first (delays the frontend) |
| D2 | No client-side optimistic edits; drags preview locally and commit on release | Port operations to TS for full optimistic updates (duplicate logic) |
| D3 | Soft lock (warning banner) while an agent job runs | Hard lock the timeline; or no warning |
| D4 | React Router v7 | TanStack Router (more type-safe, more setup) |
| D5 | Custom timeline, no library | A timeline library (less code, harder to fit our model) |
| D6 | Desktop only (≥ 1280 px) | Responsive / tablet support |

## 12. Implementation notes

What changed between this plan and the build, and why. The goldfish test (workflow step 3) was skipped: the implementing session wrote the plan.

| # | Change | Why |
|---|---|---|
| N1 | **oxlint** instead of ESLint; import boundaries via `no-restricted-imports` overrides | The Vite template ships oxlint; it covers the same rules (hooks, boundaries, cycles) much faster |
| N2 | **TypeScript 5.9** instead of the template's 7.0 | openapi-typescript (and parts of the ecosystem) require TS 5 |
| N3 | **React Router 8** (library mode) instead of v7 | Current version at install time; same API |
| N4 | shadcn components live in `src/shared/ui` (aliases changed in `components.json`) | Matches the planned `shared/` structure |
| N5 | No `next-themes`: dark theme via `class="dark"` on `<html>`; Sonner fixed to dark | next-themes injects a `<script>` that React 19 warns about in a client-only app; one theme for now |
| N6 | Shared editor state and the edit path live in `features/editor/model` (separate entry point from the page) | Lets every feature import the model without importing the page (no cycles) |
| N7 | Preview clock follows the active `<video>`'s `currentTime` inside clips (wall time in gaps) instead of a pure rAF master clock with drift correction | Buffering can never desync picture and playhead; simpler |
| N8 | Inspector uses commit-on-blur inputs instead of react-hook-form | One undo step per field change; RHF + zod is used where it fits (new-project dialog) |
| N9 | Backend change: document models mark defaulted fields required in response schemas | Generated types otherwise made always-present fields optional (backend plan I10) |
| N10 | openapi-typescript runs with `--default-non-nullable=false` | Request params with server-side defaults stay optional in `op()` |
| N11 | Editor route is lazy-loaded; chunk warning limit raised to 800 kB | Vendor code is ~210 kB gzipped; desktop-only app |

### Acceptance status (2026-11-11)

| Milestone | Status | Evidence |
|---|---|---|
| F1 scaffold | met | `npm run check` passes (tsc, oxlint with zero warnings, Prettier, 98 tests); `docker compose up` serves the app on :5173 with a "connected" indicator |
| F2 projects | met | create/open/delete in the browser; e2e creates and deletes a project |
| F3 shell + library | met | resizable layout; upload with progress; 413/415 messages (unit-tested) |
| F4 timeline + inspector | met | every v1 operation via mouse or keyboard; component tests assert the committed operation groups and conflict/validation handling |
| F5 preview | met | verified in a real browser: playback across three clips with buffer swaps at boundaries, text overlay at export positions, last frame at the end |
| F6 undo/redo, history, export | met | e2e: split → ripple delete → undo → export → download MP4 |
| F7 agent panel | met | real model in the browser and in e2e (`E2E_AGENT=1`): request → summary → one-click undo; failure states component-tested |
| F8 polish + e2e | met | shortcuts dialog, accessible timeline items, Playwright flows green, AGENTS.md in every feature folder |

