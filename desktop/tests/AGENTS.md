# tests/

## Purpose
GoogleTest suites for the desktop app. Case tables are value-parameterized over JSON files.

## Contents
- `document_json_test.cpp`: every fixture loads and writes exactly as the web app does and validates against the Pydantic schema; every rejected document is rejected; the generated schema matches `schemas/document.schema.json`.
- `operation_cases_test.cpp`: runs every shared case in `cases/operations/`. `OPERATION_CASES_DIR` points it at another folder of case files.
- `operations_test.cpp`: what the shared cases can't express: param errors and conversions, tool schemas, read tools, invariants.
- `agent_test.cpp`: the text and tools the model gets, whole runs with a scripted model, and what a run does when things fail. `AGENT_VIEWS` points it at another views file.
- `chat_client_test.cpp`: the HTTP client against a small local server.
- `analysis_test.cpp`: the analyzers on `fixtures/media/`, and the rules for words, shots and captions. No speech model needed.
- `playback_test.cpp`: frame times, the picture store, the ring buffer, colours, and decoding. `PLAYBACK_CLIPS` adds the videos of a folder (`scripts/make_playback_clips.sh`; takes about two minutes).
- `support.hpp`: JSON and fixture helpers.
- `fixtures/tools.json`, `fixtures/read_tools.json`: the web app's agent tool schemas and read-tool results.
- `fixtures/agent_tools.json`, `agent_views.json`, `agent_runs.json`: the web app's tool definitions, perception answers and logs, and complete requests of scripted runs. Made by `backend/scripts/export_agent_fixtures.py`.
- `fixtures/media/`: three small generated files, and in `expected.json` what the web app finds in them.
- `fixtures/web_projects/`: the six projects in the web app's development database. `stored` is the JSON as saved, `loaded` is what the Pydantic model makes of it.
- `fixtures/constructed.json`: the same pairs for what those projects lack (audio tracks, flags, omitted defaults, non-ASCII text).
- `fixtures/rejected.json`: documents the Pydantic model rejects.
- `fixtures/pydantic-document.schema.json`: `ProjectDocument.model_json_schema(mode="serialization")`, exported once (plan 12, D11).

## How it fits in
The fixtures and the shared cases are the evidence that the C++ and web apps behave the same.

## Gotchas
- Expected values come from Pydantic. Never regenerate them, or the tool, agent and media fixtures, from C++ output.
- After a change to the agent on the Python side, from `backend/`: `python -m scripts.export_agent_fixtures ../desktop/tests/fixtures`. With `--random N --seed S` it writes random cases to compare; don't commit those.
- Whole runs with the speech model are not tested here. `plans/results/12-step4-5-agent-analyzers-2026-12-20.md` says what was compared by hand.
- Compare parsed JSON, not text: key order differs.
- Don't add documents from project history: their text overlays contain people's names.
