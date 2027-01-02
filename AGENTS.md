# AGENTS.md

Guidance for anyone, human or AI agent, working in this repository. Read it before making changes.

## What we're building

An **agentic video editor for the Mac**: one native app. It has two ways to edit:

1. **A conventional editor**: media library, preview player, and a multi-track timeline where you can trim, split, move, and layer clips. It should feel like an ordinary video editor.
2. **An editing agent**: the user describes an edit in natural language ("cut the silences", "put the title card over the first 3 seconds"), and the agent carries it out on the same project.

Both paths edit the same project. The user can always see, adjust, and undo what the agent did.

**We start simple and build up.** Every design choice should make it easy to add the next operation without rewriting the previous ones.

**The web app is gone.** The first version was a web app (FastAPI, React, a TypeScript compositor). Plan 18 removed it on purpose. Its last state is the git tag `web-final`; read a file with `git show web-final:<path>`. Where code or plans say "the web app", they mean that version. Don't bring it back.

## Stack

| Layer | Choice |
|---|---|
| App | **C++20**, **Qt 6.10.3** (QML), Apple Silicon Macs from macOS 13 |
| Media | **FFmpeg's libraries** (LGPL parts only) with VideoToolbox; drawing with Metal through Qt |
| Speech | **whisper.cpp**, on the user's Mac |
| Project file | One **SQLite** file per project; it points to the media and never holds it |
| LLM | Any OpenAI-compatible server. The app's default is Anthropic (Claude); development builds and the evaluations use what `.env` says, now NRP (`NRP_BASE_URL`, `NRP_API_KEY`) |
| Evaluations | A little **Python** in `evals/`. It doesn't ship |

Don't add frameworks, services, or infrastructure beyond this without a reason recorded in a plan.

## Core architecture rules

These keep the project maintainable as features grow. Break one only after a deliberate discussion.

### 1. The project document is the single source of truth

A project is a **declarative, serializable timeline model**: tracks, clips (source media reference plus in/out points plus timeline position), text overlays, and later effects. It is plain data, defined once as C++ structs in `src/document/`.

- Media files are never modified. Edits change the document; export makes a new file.
- Preview and export are both derived from the document, through the same playback rules (`src/playback/`) and the same drawing code.
- **Times are integer milliseconds** in the document and the operations, never floats or seconds. Milliseconds don't land exactly on frames; `src/playback/` rounds to the nearest frame. Projects default to 60 fps.

### 2. All edits go through one set of operations

Every change to a project is a typed **operation** (e.g. `trim_clip`, `split_clip`, `add_text`). The UI and the agent use **the same operations**. Neither may write to the document by another route.

Each operation:
- has a validated, typed input struct;
- is a pure function: `(document, params) -> new document`, or a clear validation error;
- lives in its own module and is registered in one place.

**Adding a feature usually means adding an operation.**

### 3. The agent edits only through operations

The agent never runs FFmpeg, writes files, or edits the document directly. It gets the project and what is known about the footage, and answers with **tool calls that map one-to-one to registered operations**, plus read-only tools for looking things up.

- Validate every agent tool call exactly like an edit from the UI. Treat model output as untrusted input.
- The agent's edits are applied as a group that can be undone in one step.
- No code or prompt may depend on a particular model's name.

### 4. Folders depend on each other in one direction

`tests/layers_test.cpp` says which folder of `src/` may include which. A new dependency needs a decision first (D-021). The core (document, operations, footage, playback, model, agent) is plain C++ without Qt or Apple headers.

## Repository layout

- `src/`: the app. Each folder has an `AGENTS.md`.
  - `document/`: the project document and its JSON.
  - `operations/`: every edit and read-only tool, registered by name.
  - `footage/`: the footage index and its place on the timeline.
  - `model/`: talking to a language model. `agent/`: the editing agent and its tools.
  - `media/`: reading media files with FFmpeg's libraries. `analysis/`: makes the footage index: silences, transcript, shots, faces, captions.
  - `processing/`: files made from originals: stabilised, without noise, only the voice.
  - `project/`: the open project and its file: history, media, saving.
  - `playback/`: works out what is on the screen and in the sound at each moment. `timeline/`: snapping and drags.
  - `engine/`: plays it: decoding, sound, drawing. `export/`: videos, sound, GIFs, pictures, caption files.
  - `app/`: the window, agent panel, indexing, settings. `cli/`: `editor-cli`, the agent and analyzers as a command.
- `tests/`: GoogleTest. `cases/` holds the case tables, `fixtures/` what the web app produced.
- `evals/`: judges the agent with real models; Python, run by hand.
- `schemas/document.schema.json`: the JSON Schema generated from the C++ structs, committed so that format changes show up in review.
- `scripts/`: `package_app.sh` makes the disk image, `make_icon.sh` the icon, `make_playback_clips.sh` test clips, `measure_playback.sh` runs the playback test on them.
- `packaging/`: `Info.plist` and icon of the app.
- `CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`, `triplets/`: the build, for macOS 13 on Apple Silicon.
- `.clang-format`, `.clang-tidy`, `.claude/`: C++ style, lint rules, and the hook that applies them.
- `.github/workflows/desktop-tests.yml`: GitHub runs the tests.
- `README.md`: for visitors, with its screenshots in `docs/images/`.
- `plans/`: specs, critiques and results; start with [plans/README.md](plans/README.md). `DECISIONS.md`: why each decision was made.
- `build/`, `data/` (footage and saved runs of the evaluations), `.env`: not in git.

Large folders of `src/` have subfolders by job (D-019): the top holds what other folders mostly use or what ties the parts together. Look for a part to split off when a folder grows past about 15 files. Includes name the whole path from `src/`. Subfolders have no `AGENTS.md`; the parent's lists their files.

## Build and test

Needs Command Line Tools with Apple clang 21 (the version tested; clang 14 can't compile reflect-cpp), CMake 3.25+, Ninja, and vcpkg. From the repo root:

```
export VCPKG_ROOT=~/vcpkg
cmake --preset debug          # the first run also builds the dependencies
cmake --build --preset debug
ctest --preset debug
```

The window needs Qt 6.10.3 (`uvx --from aqtinstall aqt install-qt mac desktop 6.10.3 clang_64 -O ~/Qt -m qtshadertools`; no Qt account or Xcode needed):

```
export QT_ROOT=~/Qt/6.10.3/macos
cmake --preset app-release
cmake --build --preset app-release
open build/app-release/editor.app
```

The preset `app` is a debug build with tests and with `EDITOR_DEV_ENV`: it reads the model key from `.env`. `app-release` doesn't; set a key in its Settings.

To give the app to someone: `scripts/package_app.sh` makes `build/package/<name>.dmg`, which needs no Qt. It is for us only: it isn't notarized (D-018).

The first configure takes long, because it builds FFmpeg and whisper.cpp. libcurl comes with macOS. `vcpkg.json` must never enable FFmpeg's `gpl` or `nonfree` features.

GitHub runs the tests of the preset `app` on `main` and in pull requests (D-020), but not for changes to documents and evaluations only. The runner is slow: a test must not count on short waits being short. Tests run at the same time: give temporary files a name of their own (`getpid()`).

After an intended format change: `UPDATE_SNAPSHOTS=1 build/debug/document_tests`, then review the schema diff.

## Style

C++ in Google style at 100 columns. When Claude Code edits a C++ file, a hook ([.claude/hooks/cpp-lint.sh](.claude/hooks/cpp-lint.sh), D-004) formats it and sends clang-tidy findings back to Claude. It needs `uv` and `jq`, and a configured `build/debug`. By hand:

```
uvx clang-format@21.1.8 -i <files>
uvx clang-tidy@21.1.6 -p build/debug --quiet --extra-arg=-isysroot --extra-arg="$(xcrun --show-sdk-path)" <file.cpp>
```

## Conventions

- **Small, focused changes.** Do what the task asks. Don't refactor unrelated code in the same change.
- **Python (`evals/`):** type hints everywhere; `ruff` and `mypy`.
- **Tests.** Cover operations and planning with unit tests, table-driven where cases differ only in data. Tests use a scripted model, never the network. Details in [tests/AGENTS.md](tests/AGENTS.md).
- **No dead scaffolding.** Don't add placeholder code, unused abstractions, or config for features that don't exist yet.

## Secrets and config

- Development builds and the evaluations read `.env` at the repo root. `.env` is git-ignored. **Never commit it or print secrets in logs.** No build may contain the key itself.
- When you add a new variable, add it with a placeholder value and a comment to `.env.example`.

## Development workflow: the elephant and the goldfish

This is the established way we build features in this project. It applies to humans and AI agents alike.

- **The elephant never forgets.** It is the project's written memory, kept in the repo: the AGENTS.md context hierarchy plus one spec per feature in `plans/`. Anything that matters lives here.
- **The goldfish remembers nothing.** Every implementation session (a fresh AI session, or a teammate who missed the discussion) starts with zero memory of the conversations that produced the design. It knows only what the elephant holds.

**The rule:** a decision made in a conversation does not exist until it is written into a spec or an AGENTS.md. If a goldfish cannot implement something correctly from the elephant alone, the elephant is missing something. Fix the document, not the conversation.

### The elephant: what it holds

1. **Context hierarchy.** An `AGENTS.md` in the repo root and in every significant directory beneath it (e.g. `src/operations/`). Leaf files summarize their directory; parent files summarize their children's AGENTS.md files, not the raw source. Each source-directory AGENTS.md has:
   - **Purpose:** one or two sentences.
   - **Contents:** one line per file, what it does.
   - **How it fits in:** its role relative to the parent.
   - **Gotchas:** invariants, TODOs, anything easy to assume away.

   The root file also holds project-wide rules and decisions.
2. **Specs.** `plans/NN-<feature-slug>.md`, one file per feature, numbered in order, **kept forever** (never overwritten by the next feature). Each spec has: **Problem**, **Technical plan**, **Alternatives** (what was considered and why it lost), and **Detailed implementation** (precise enough to name what changes and how). Results of evaluations and experiments go in `plans/results/`. Once a spec is **fully implemented** (and its results recorded), it moves to `plans/completed/` under the same name, and every link to it is updated in the same change. Specs still in progress, master plans with open phases, and trackers stay in `plans/`.
3. **Decision log.** [`DECISIONS.md`](DECISIONS.md) at the repo root records **why** each design or process decision was made (options, reasoning, accepted downsides, when to revisit), one numbered entry per decision, append-only (skill: `decision-implications`). Specs keep their own decision tables; the log holds the reasoning.
4. **`CLAUDE.md` shims.** Every directory with an `AGENTS.md` also has a `CLAUDE.md` containing only `@AGENTS.md`, so Claude Code loads the hierarchy automatically while other agents read `AGENTS.md` directly. Always edit `AGENTS.md`, never the shim.

### Plan tracking

Start with [plans/README.md](plans/README.md). Keep current plans at stable paths; use a Plan tracking block for lifecycle (`draft`, `ready`, `implementing`, `completed`, `retired`), goldfish outcome, reviewed revision/report, blockers and one next action. Track large plans per stage. Goldfish reviews and approvals are separate: substantive spec changes require a fresh scoped review; missing legacy evidence is `not-recorded`, never an assumed pass. Update the local index with every tracking change. `completed/` is for finished, validated plans; `critiques/` for reviews; `results/` for evidence; create `retired/` only when a plan is abandoned or superseded. The full convention is in [plans/README.md](plans/README.md#tracking-convention).

### The workflow for every non-trivial feature

1. **Design discussion** (no code). Scope the feature, load only the relevant AGENTS.md chain (the touched directories plus their ancestors), and discuss the design until decisions are made. Skills: `design-discussion`, `grill-me`.
2. **Write the spec** into `plans/` (skill: `write-spec`). Test it against the question: could someone with zero memory of the discussion implement this correctly from the spec and the context hierarchy alone?
3. **Goldfish test** in a genuinely fresh session (skill: `goldfish-test`), loading only the spec and its relevant AGENTS.md chain. Three checks: **comprehension** (explain it back; does it match what was agreed?), **critic** (holes, ambiguities, unstated assumptions), **readiness** (could implementation start right now with no follow-up questions?). Every gap goes back into the spec before implementation starts.
4. **Implement** in fresh sessions from the spec. Large specs are split into steps; each step can be its own goldfish session.
5. **Feed the elephant.** In the same change as the code: log new decisions in `DECISIONS.md`; create or update the AGENTS.md (and CLAUDE.md shim) of every directory the change created or altered, updating ancestors only if their summary changes; update the spec if the implementation diverged from it; record results in `plans/results/`.

Small fixes that change no design decisions skip steps 1 to 3 but never step 5.
