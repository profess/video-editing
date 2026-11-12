# app/operations/

## Purpose
Every edit as a registered, pure operation `fn(doc, params, ctx) -> OperationResult`, plus the agent's read-only tools. The registry is the single source for the edit API union, the agent's tools, and dispatch (plan §3).

## Contents
- `registry.py`: `operation()` decorator, `REGISTRY`, `EditContext` (assets + `new_id`), `OperationResult`, `OperationError` (stable `rule` codes), `apply_operation()` (copy, apply, sort, validate invariants), `run_read_tool()`, `parse_params()`.
- `common.py`: lookups, overlap/time checks, and `ripple()`: the simple sync-lock rule (shift clips and text starting at/after a point).
- `placement.py`: `make_room()`: the make-room rule used by `add_clip` / `move_clip` with `make_room=true` (plan 04): dropped inside a clip -> insert at its nearest edge (a move closes its old slot); in empty space -> land exactly, push later clips by the shortfall. Not an operation itself.
- One module per operation: `add_clip.py`, `delete_clip.py`, `move_clip.py`, `trim_clip.py`, `split_clip.py`, `remove_ranges.py`, `add_text.py`, `update_text.py`, `delete_text.py`.
- `text_common.py`: `TextStylePatch` and `check_text()` shared by the text operations.
- `read_tools.py`: `get_project`, `get_media_info`, `list_assets` (`mutates=False`), and `project_view()` / `asset_view()` used for the agent's view.
- `__init__.py`: imports every module so all operations are registered.

## How it fits in
Called by `services/edits.py` (API and agent saves) and `agent/loop.py`. No I/O. mypy strict.

## Gotchas
- `make_room` coordinates are the timeline **as it is now** (before the moved clip is lifted). The old `move_clip insert` flag (with "after lifting" coordinates) was removed in plan 04. The frontend mirrors `make_room()` as `makeRoom()` in `features/timeline/geometry.ts`; both test the canonical cases R1-R16 of plan 04 §4.1, so change both together.
- `remove_ranges` (plan 03 §4.14): ranges are timeline times of the document *before* the call; they are merged, edges less than one frame inside a clip snap to the clip edge (no slivers), and cuts run left to right so new ids follow timeline order. Only a clip split in two gets a new id.
- **Params docstrings and `Field(description=...)` are the LLM tool descriptions.** Write them for the agent.
- Adding an operation: new module + import in `__init__.py` + table-driven tests. The API union and agent tools pick it up automatically.
- Schema-level param errors (types, ranges, colour format) surface as rule `params_invalid` with the field path; domain rules have their own codes.
- `ctx.new_id` must be the only id source, so agent saves can replay the same ids.
