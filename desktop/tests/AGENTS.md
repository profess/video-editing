# tests/

## Purpose
GoogleTest suites for the desktop app. Case tables are value-parameterized over JSON files.

## Contents
- `document_json_test.cpp`: every fixture loads and writes exactly as the web app does and validates against the Pydantic schema; every rejected document is rejected; the generated schema matches `schemas/document.schema.json`.
- `operation_cases_test.cpp`: runs every shared case in `cases/operations/`. `OPERATION_CASES_DIR` points it at another folder of case files.
- `operations_test.cpp`: what the shared cases can't express: param errors and conversions, tool schemas, read tools, invariants.
- `support.hpp`: JSON and fixture helpers.
- `fixtures/tools.json`, `fixtures/read_tools.json`: the web app's agent tool schemas and read-tool results.
- `fixtures/web_projects/`: the six projects in the web app's development database. `stored` is the JSON as saved, `loaded` is what the Pydantic model makes of it.
- `fixtures/constructed.json`: the same pairs for what those projects lack (audio tracks, flags, omitted defaults, non-ASCII text).
- `fixtures/rejected.json`: documents the Pydantic model rejects.
- `fixtures/pydantic-document.schema.json`: `ProjectDocument.model_json_schema(mode="serialization")`, exported once (plan 12, D11).

## How it fits in
The fixtures and the shared cases are the evidence that the C++ and web apps behave the same.

## Gotchas
- Expected values come from Pydantic. Never regenerate them, or the tool fixtures, from C++ output.
- Compare parsed JSON, not text: key order differs.
- Don't add documents from project history: their text overlays contain people's names.
