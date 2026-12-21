# src/document/

## Purpose
The project document (schema v2) as C++ structs, and its JSON. The structs are the schema's source of truth for the desktop app.

## Contents
- `document.hpp`: the structs, field descriptions and limits. Mirrors `backend/app/domain/document.py`.
- `document_json.hpp/.cpp`: `parse_document` (JSON to document, or an error), `write_document`, `document_schema`. The only file that includes `rfl/json.hpp`, which is slow to compile.

## How it fits in
Everything else in the app will depend on this; it depends on nothing in the app.

## Gotchas
- **Optional field:** `rfl::DefaultVal<Description<..., T>>`, with the description *inside*; the other way round crashes schema generation. **Required field:** a plain member. If its limit rejects an empty value (`name`), give it a valid initializer, because reflect-cpp default-constructs the struct before reading; a missing value is still an error.
- Don't use `rfl::DefaultIfMissing`: it makes every field optional.
- `kind` is an ordinary field on each track, not a `Tag`; with a `Tag`, generating the schema crashes.
- `Characters<Min, Max>` counts characters like Pydantic. `rfl::Size` on a string counts bytes and would reject valid emoji names.
- The parser ignores unknown fields, like the web app, so opening and saving a newer document drops them.
- Older web documents lack fields added later (`hidden`, `muted`). They load with defaults, so the written JSON has more fields than the stored one.
- Range rules (no negative time, overlaps, one-frame minimum) are invariants checked after an operation, not here, as in Python.
- reflect-cpp's errors name nested fields but not list positions (`ranges`, `start_ms`; not `ranges.0.start_ms`). Operations must report the dotted path themselves (step 3).
