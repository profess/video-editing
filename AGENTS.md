# AGENTS.md

Guidance for anyone, human or AI agent, working in this repository. Read it before making changes.

## What we're building

An **agentic video editing platform**, delivered as a web app. It has two ways to edit:

1. **A conventional editor**: media library, preview player, and a multi-track timeline where you can trim, split, move, and layer clips. It should feel like an ordinary video editor.
2. **An editing agent**: the user describes an edit in natural language ("cut the silences", "put the title card over the first 3 seconds", "make the intro clip half speed"), and the agent carries it out on the same project.

Both paths edit the same project. The user can always see, adjust, and undo what the agent did.

**We start simple and build up.** The first version handles one or a few clips and basic operations (trim, split, reorder, delete, concatenate, add text). Effects, transitions, audio work, and multi-step agent plans come later. Every design choice should make it easy to add the next operation without rewriting the previous ones.

## Stack

| Layer | Choice |
|---|---|
| Backend | Python, **FastAPI** |
| Frontend | **Vite + React + TypeScript + shadcn/ui** (Tailwind) |
| Relational DB | **MySQL** for metadata only: projects (document as JSON), assets, edit history, jobs. Never video files. |
| Rendering / media | **FFmpeg** (invoked from the backend) |
| Export renderer | A separate **Node service** (`renderer/`): Playwright's headless **Chromium** runs the TypeScript **compositor** (`compositor/`: Canvas 2D, WebCodecs, `OfflineAudioContext`), FFmpeg muxes the MP4 (plan 07 G9). Behind `EXPORT_RENDERER=compositor` until A5 makes it the default. |
| LLM | NRP managed LLMs, OpenAI-compatible API (`NRP_BASE_URL`, `NRP_API_KEY` in `.env`) |
| Media storage | **Local disk** behind the storage interface for the POC; S3-compatible blob storage (S3 / R2 / MinIO) later. |

Don't add frameworks, services, or infrastructure beyond this without a reason recorded in a plan (see [Plans](#plans)).

## Core architecture rules

These keep the project maintainable as features grow. Break one only after a deliberate discussion.

### 1. The project document is the single source of truth

A project is a **declarative, serializable timeline model**: tracks, clips (source media reference plus in/out points plus timeline position), text overlays, and later effects. It is plain data, defined once as Pydantic models on the backend, with matching TypeScript types on the frontend.

- Media files are never modified in place. Edits change the project document; rendering produces new output.
- The preview and the final export are both derived from the document.
- **Preview is proxy-based:** on upload the backend generates a low-res, browser-friendly proxy of each asset; the frontend composes the live preview from proxies following the document; exports render from the original files with FFmpeg. Details in [backend/AGENTS.md](backend/AGENTS.md#preview-proxy-based-decided).
- **Times are integer milliseconds** throughout the document and operations; projects default to 60 fps output.

### 2. All edits go through one set of operations

Every change to a project is a typed **operation** (e.g. `trim_clip`, `split_clip`, `move_clip`, `delete_clip`, `add_text`). The UI and the agent use **the same operations**. Neither is allowed to write to the document by another route.

Each operation:
- has a validated, typed input schema (Pydantic);
- is a pure function: `(document, params) -> new document`, or a clear validation error;
- lives in its own module and is registered in one place.

This gives us undo/redo (keep the operation history), auditability of what the agent did, and testability (operations are pure and need no video files to test). **Adding a feature usually means adding an operation.**

### 3. The agent is a planner over operations

The agent never runs FFmpeg, writes files, or edits the document directly. It receives the current project state (and, later, media metadata such as duration, transcript, or detected silences) and responds with **tool calls that map one-to-one to registered operations**. The operation schemas are the tool definitions, so a new operation is automatically available to the agent.

- Validate every agent tool call exactly like a UI request. Treat model output as untrusted input.
- Agent-produced edits are applied as a group that can be undone in one step.
- Keep prompts and the LLM client in their own module, behind an interface, so the model or provider can change.

### 4. Rendering is a separate stage

A renderer compiles the project document into FFmpeg commands and runs them. Rendering can be slow, so it runs as a background job with status the frontend can poll (or stream), never inside a request handler. Keep the compile step (document → FFmpeg arguments) pure so it can be unit-tested without running FFmpeg.

Two export paths exist until A5 ([plans/07-execution.md](plans/07-execution.md)): the default FFmpeg compiler (`backend/app/render/compiler.py`; main track + text only) and, with `EXPORT_RENDERER=compositor`, the **renderer service**, which draws every frame with the shared `compositor/` package (pure `sceneAt`/`audioPlan`, also meant for the editor preview in A4) and reads media only through backend URLs. The pure-compile rule holds there too: scene, audio plan, and FFmpeg arguments are pure functions with case-table tests.

### 5. Storage behind an interface

All reads and writes of media and render output go through a storage abstraction (start with a local-disk implementation). No code outside it should build file paths to media directly. This is what will let us move to blob storage later without touching the rest of the code.

## Repository layout (target)

Create directories as they become needed. Don't scaffold empty ones. Every significant directory gets an `AGENTS.md` (and `CLAUDE.md` shim) when it is created; see [the elephant](#the-elephant-what-it-holds).

```
backend/
  app/
    main.py          # FastAPI app, router registration
    api/             # HTTP routes: thin, call into services
    models/          # Pydantic project document + API schemas
    operations/      # one module per edit operation + registry
    agent/           # LLM client, prompts, tool-call → operation mapping
    render/          # document → FFmpeg compilation and job runner
    media/           # probing (ffprobe), frames, footage index analyzers; later thumbnails, waveforms
    storage/         # storage interface + local implementation
    db/              # MySQL models and migrations (when added)
  tests/
frontend/
  src/
    app/             # providers, router, route errors
    shared/          # api/ (generated types + client), lib/, hooks/, ui/ (shadcn, generated)
    features/        # one folder per feature: projects, editor (+ editor/model), library,
                     # timeline, preview, inspector, agent, history, export
    test/            # test DSL, MSW fake backend, render helpers
  e2e/               # Playwright tests against the running stack
compositor/          # @editor/compositor: shared TypeScript scene/audio/draw rules (types generated from OpenAPI)
renderer/            # @editor/renderer: export service (Node + Playwright Chromium + FFmpeg), port 8300
package.json         # npm workspaces: compositor, frontend, renderer (one root package-lock.json)
plans/               # design docs and decisions; completed/ holds fully implemented specs
```

## Conventions

- **Small, focused changes.** Do what the task asks. Don't refactor unrelated code in the same change.
- **Types at the boundaries.** Pydantic for every API request and response. Keep frontend types in sync with backend models; generating them from the OpenAPI schema is preferred over hand-copying.
- **Thin routes.** Route handlers parse input, call a service or operation, and return. Logic lives elsewhere.
- **Tests.** Every operation and the render compiler get unit tests. Tests must not need network access or an LLM. Fake the LLM client in tests. Follow the testing philosophy: keep scenario data local, prefer table-driven tests, avoid primitive obsession, use domain-specific assertions, and use an embedded DSL where the language allows (details for Python in [backend/AGENTS.md](backend/AGENTS.md#testing-philosophy)).
- **Python:** type hints everywhere; format and lint with `ruff`; tests with `pytest`.
- **Frontend:** TypeScript strict mode; add UI components through the shadcn CLI. All edits go through `useEditProject().commit()`; feature import boundaries are lint-enforced. Details in [frontend/AGENTS.md](frontend/AGENTS.md).
- **No dead scaffolding.** Don't add placeholder code, unused abstractions, or config for features that don't exist yet.

## Secrets and config

- Configuration comes from environment variables loaded from `.env` at the repo root. `.env` is git-ignored. **Never commit it or print secrets in logs.**
- When you add a new variable, add it with a placeholder value and a comment to `.env.example`.

## Development workflow: the elephant and the goldfish

This is the established way we build features in this project. It applies to humans and AI agents alike.

- **The elephant never forgets.** It is the project's written memory, kept in the repo: the AGENTS.md context hierarchy plus one spec per feature in `plans/`. Anything that matters lives here.
- **The goldfish remembers nothing.** Every implementation session (a fresh AI session, or a teammate who missed the discussion) starts with zero memory of the conversations that produced the design. It knows only what the elephant holds.

**The rule:** a decision made in a conversation does not exist until it is written into a spec or an AGENTS.md. If a goldfish cannot implement something correctly from the elephant alone, the elephant is missing something. Fix the document, not the conversation.

### The elephant: what it holds

1. **Context hierarchy.** An `AGENTS.md` in the repo root, in `backend/` and `frontend/`, and in every significant source directory beneath them (e.g. `backend/app/operations/`). Leaf files summarize their directory; parent files summarize their children's AGENTS.md files, not the raw source. Each source-directory AGENTS.md has:
   - **Purpose:** one or two sentences.
   - **Contents:** one line per file, what it does.
   - **How it fits in:** its role relative to the parent.
   - **Gotchas:** invariants, TODOs, anything easy to assume away.

   The root and `backend/`/`frontend/` files also hold project-wide rules and decisions (as they do now).
2. **Specs.** `plans/NN-<feature-slug>.md`, one file per feature, numbered in order, **kept forever** (never overwritten by the next feature). Each spec has: **Problem**, **Technical plan**, **Alternatives** (what was considered and why it lost), and **Detailed implementation** (precise enough to name what changes and how). Results of evaluations and experiments go in `plans/results/`. Once a spec is **fully implemented** (and its results recorded), it moves to `plans/completed/` under the same name, and every link to it is updated in the same change. Specs still in progress, master plans with open phases (e.g. `07-foundations.md`), trackers, and `open-decisions.md` stay in `plans/`.
3. **Decision log.** [`DECISIONS.md`](DECISIONS.md) at the repo root records **why** each design or process decision was made (options, reasoning, accepted downsides, when to revisit), one numbered entry per decision, append-only (skill: `decision-implications`). Specs keep their own decision tables; the log holds the reasoning.
4. **`CLAUDE.md` shims.** Every directory with an `AGENTS.md` also has a `CLAUDE.md` containing only `@AGENTS.md`, so Claude Code loads the hierarchy automatically while other agents read `AGENTS.md` directly. Always edit `AGENTS.md`, never the shim.

### The workflow for every non-trivial feature

1. **Design discussion** (no code). Scope the feature, load only the relevant AGENTS.md chain (the touched directories plus their ancestors), and discuss the design until decisions are made. Skills: `design-discussion`, `grill-me`.
2. **Write the spec** into `plans/` (skill: `write-spec`). Test it against the question: could someone with zero memory of the discussion implement this correctly from the spec and the context hierarchy alone?
3. **Goldfish test** in a genuinely fresh session (skill: `goldfish-test`), loading only the spec and its relevant AGENTS.md chain. Three checks: **comprehension** (explain it back; does it match what was agreed?), **critic** (holes, ambiguities, unstated assumptions), **readiness** (could implementation start right now with no follow-up questions?). Every gap goes back into the spec before implementation starts.
4. **Implement** in fresh sessions from the spec. Large specs are split into steps; each step can be its own goldfish session.
5. **Feed the elephant.** In the same change as the code: log new decisions in `DECISIONS.md`; create or update the AGENTS.md (and CLAUDE.md shim) of every directory the change created or altered, updating ancestors only if their summary changes; update the spec if the implementation diverged from it; record results in `plans/results/`.

Small fixes that change no design decisions skip steps 1 to 3 but never step 5.
