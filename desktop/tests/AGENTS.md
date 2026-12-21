# tests/

## Purpose
GoogleTest suites for the desktop app. Case tables are value-parameterized over JSON files.

## Contents
- `document_json_test.cpp`: every fixture loads and writes exactly as the web app does and validates against the Pydantic schema; every rejected document is rejected; the generated schema matches `schemas/document.schema.json`.
- `fixtures/web_projects/`: the six projects in the web app's development database. `stored` is the JSON as saved, `loaded` is what the Pydantic model makes of it.
- `fixtures/constructed.json`: the same pairs for what those projects lack (audio tracks, flags, omitted defaults, non-ASCII text).
- `fixtures/rejected.json`: documents the Pydantic model rejects.
- `fixtures/pydantic-document.schema.json`: `ProjectDocument.model_json_schema(mode="serialization")`, exported once (plan 12, D11).

## How it fits in
The fixtures are the evidence that the C++ and web formats match.

## Gotchas
- Expected values come from Pydantic. Never regenerate them from C++ output.
- Compare parsed JSON, not text: key order differs.
- Don't add documents from project history: their text overlays contain people's names.
