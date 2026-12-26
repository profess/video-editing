# tests/

## Purpose
GoogleTest suites for the desktop app. Case tables are value-parameterized over JSON files.

## Contents
- `layers_test.cpp`: which folder of `src/` may include which.
- `document_json_test.cpp`: every fixture loads and writes exactly as the web app does and validates against the Pydantic schema; every rejected document is rejected; the generated schema matches `schemas/document.schema.json`.
- `operation_cases_test.cpp`: runs every shared case in `cases/operations/`. `OPERATION_CASES_DIR` points it at another folder of case files.
- `operations_test.cpp`: what the shared cases can't express: param errors and conversions, tool schemas, read tools, invariants.
- `footage_test.cpp`: search, likely mistakes and retakes on hand-made footage.
- `agent_test.cpp`: the tools and their answers against the web app's, the prompt, whole runs and the review round with a scripted model, and what a run does when things fail. `AGENT_VIEWS` points it at another views file.
- `chat_client_test.cpp`: the HTTP client against a small local server.
- `analysis_test.cpp`: the analyzers on `fixtures/media/`, and the rules for words, shots and captions. No speech model needed.
- `playback_test.cpp`: frame times, the picture store, the ring buffer, colours, and decoding. `PLAYBACK_CLIPS` adds the videos of a folder (`scripts/make_playback_clips.sh`; takes about two minutes).
- `project_test.cpp`: the project file: reopening, undo across reopening, failed writes, a killed writer, locks, moved media, proposals.
- `planner_test.cpp`, `timeline_test.cpp`: the web app's case tables for scene, sound, text layout, snapping and drags.
- `preview_test.cpp`: the right picture and sound across cuts and layers.
- `drawing_test.cpp`: pictures and texts drawn by the GPU, without a window.
- `export_test.cpp`: exported frames match the preview, sound sits right, cancelling leaves nothing.
- `app_test.cpp`: the classes behind the window: commands, lists, drags, messages.
- `app_agent_test.cpp`: runs, reviews, indexing, settings and the model download, with a scripted model.
- `window_test.cpp`: the real window with mouse and keys. `QT_QPA_PLATFORM=cocoa SCREENSHOTS=<folder>` also saves pictures of it.
- `demo_run.cpp`: not a test suite: the script of `DEMO.md` with the real models, by hand: `demo_run <folder with talk.mp4 and broll.mp4> <results folder>`.
- `editor_fixture.hpp`: an open project with media, a fake Keychain, for the two app suites.
- `support.hpp`: JSON and fixture helpers.
- `fixtures/tools.json`, `fixtures/read_tools.json`: the web app's agent tool schemas and read-tool results.
- `fixtures/agent_tools.json`, `agent_views.json`, `agent_revisions.json`: the web app's tool definitions, perception answers and logs, prompts that revise a proposal, and a project to start tests from. Made by `backend/scripts/export_agent_fixtures.py`.
- `fixtures/media/`: small generated files. `expected.json` is what the web app finds in three of them. `beeps_44.mkv` and `beeps_48.mkv` beep every second and have a hole in the sound; `cuts.mkv` has cuts at 4, 7.5 and 11 s and a keyframe every second.
- `fixtures/web_projects/`: the six projects in the web app's development database. `stored` is the JSON as saved, `loaded` is what the Pydantic model makes of it.
- `fixtures/constructed.json`: the same pairs for what those projects lack (audio tracks, flags, omitted defaults, non-ASCII text).
- `fixtures/rejected.json`: documents the Pydantic model rejects.
- `fixtures/pydantic-document.schema.json`: `ProjectDocument.model_json_schema(mode="serialization")`, exported once (plan 12, D11).

## How it fits in
The fixtures and the shared cases are the evidence that the C++ and web apps behave the same.

## Gotchas
- The app suites must not see the user's key, Keychain or preferences: use `editor_fixture.hpp`.
- Expected values come from Pydantic. Never regenerate them, or the tool, agent and media fixtures, from C++ output.
- After a change to the agent on the Python side, from `backend/`: `python -m scripts.export_agent_fixtures ../desktop/tests/fixtures`. With `--random N --seed S` it writes random cases to compare; don't commit those.
- Whole runs with the speech model are not tested here. `desktop/plans/results/12-step4-5-agent-analyzers-2026-12-20.md` says what was compared by hand.
- Compare parsed JSON, not text: key order differs.
- Don't add documents from project history: their text overlays contain people's names.
