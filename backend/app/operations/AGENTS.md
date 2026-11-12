# app/operations/

## Purpose
Every edit as a registered, pure operation `fn(doc, params, ctx) -> OperationResult`, plus the agent's read-only tools. The registry is the single source for the edit API union, the agent's tools, and dispatch (plan §3).

## Contents
- `registry.py`: `operation()` decorator, `REGISTRY`, `EditContext` (assets + `new_id`), `OperationResult`, `OperationError` (stable `rule` codes), `apply_operation()` (copy, apply, sort, validate invariants), `run_read_tool()`, `parse_params()`.
- `common.py`: lookups, overlap/time checks, and `ripple()`: the simple sync-lock rule (shift clips and text starting at/after a point).
- One module per operation: `add_clip.py`, `delete_clip.py`, `move_clip.py`, `trim_clip.py`, `split_clip.py`, `add_text.py`, `update_text.py`, `delete_text.py`.
- `text_common.py`: `TextStylePatch` and `check_text()` shared by the text operations.
- `read_tools.py`: `get_project`, `get_media_info`, `list_assets` (`mutates=False`), and `project_view()` / `asset_view()` used for the agent's view.
- `__init__.py`: imports every module so all operations are registered.

## How it fits in
Called by `services/edits.py` (API and agent saves) and `agent/loop.py`. No I/O. mypy strict.

## Gotchas
- **Params docstrings and `Field(description=...)` are the LLM tool descriptions.** Write them for the agent.
- Adding an operation: new module + import in `__init__.py` + table-driven tests. The API union and agent tools pick it up automatically.
- Schema-level param errors (types, ranges, colour format) surface as rule `params_invalid` with the field path; domain rules have their own codes.
- `ctx.new_id` must be the only id source, so agent saves can replay the same ids.
