# app/operations/

## Purpose
Every edit as a registered, pure operation `fn(doc, params, ctx) -> OperationResult`, plus the agent's read-only tools. The registry is the single source for the edit API union, the agent's tools, and dispatch (plan §3).

## Contents
- `registry.py`: `operation()` decorator (`agent=False` hides an operation from the agent's tools; the HTTP API still has it), `REGISTRY`, `EditContext` (assets + `new_id`), `OperationResult`, `OperationError` (stable `rule` codes), `apply_operation()` (copy, apply, sort, validate invariants), `run_read_tool()`, `parse_params()`.
- `common.py`: lookups across tracks (`find_clip` / `find_text` return `(track, item)`; `video_track_for` / `overlay_track_for` / `clip_track_for(doc, op, track_id, kind)` resolve an optional `track_id`, with `track_not_found` / `track_kind_mismatch`; `clips_of`), `check_unlocked`, overlap/time checks, and `ripple()`: the sync-lock rule (plans/07-a1 §4.5).
- `placement.py`: `make_room()`: the make-room rule used by `add_clip` / `move_clip` with `make_room=true` (plan 04): dropped inside a clip -> insert at its nearest edge (a move closes its old slot); in empty space -> land exactly, push later clips by the shortfall. Not an operation itself.
- One module per operation: `add_clip.py`, `delete_clip.py`, `move_clip.py`, `trim_clip.py`, `split_clip.py`, `remove_ranges.py`, `add_text.py`, `update_text.py`, `delete_text.py`.
- `tracks.py`: `add_track` (kinds video, audio, overlay; an audio track goes at the end, named "Audio N"), `delete_track`, `update_track`, `move_track` (all `agent=False` until step A5).
- `text_common.py`: `TextStylePatch` and `check_text()` shared by the text operations.
- `read_tools.py`: `get_project`, `get_media_info`, `list_assets` (`mutates=False`), and `project_view()` / `asset_view()` (incl. `has_video`) used for the agent's view.
- `__init__.py`: imports every module so all operations are registered.

## How it fits in
Called by `services/edits.py` (API and agent saves) and `agent/loop.py`. No I/O. mypy strict.

## Gotchas
- **Sync-lock ripple:** a ripple moves the edited track(s) and every unlocked track with `sync_lock` on; items starting before the edit point never move; locked tracks never move. A negative ripple that would slide clips on another moving **video or audio** track into a clip there is rejected with `ripple_blocked` (overlay items may overlap and never block). Canonical cases S1-S22: `cases/operations/sync_lock.json` at the repo root.
- **Audio tracks (plans/07-a2 §2.1):** `add_clip` onto an audio track needs an asset with audio (`asset_has_no_audio`; a video with sound is fine, only its sound plays), onto a video track an asset with video (`asset_has_no_video`); `move_clip` stays within one track kind (`track_kind_mismatch`); new clips take the class of their track (`split_clip`/`remove_ranges` use `model_copy`). Audio tracks ripple like video tracks and block a negative ripple the same way (S17-S22 in `cases/operations/sync_lock.json`).
- Every operation that changes items on a locked track raises `track_locked`. `update_track` works on locked tracks (to unlock).
- `remove_ranges` without `track_id` cuts the main track plus every unlocked sync-locked video and audio track (time disappears from the whole timeline, never blocked); with `track_id` only that track is cut and the ripple can be blocked by the others.
- Clip and text ids are unique document-wide, so edits of an existing item find its track by id; only placement (`add_clip`, `move_clip`, `remove_ranges`, `add_text`) takes `track_id`.
- The agent's `project_view` shows every track and attributes each item to its track.
- `make_room` coordinates are the timeline **as it is now** (before the moved clip is lifted). The old `move_clip insert` flag (with "after lifting" coordinates) was removed in plan 04. The frontend mirrors `make_room()` as `makeRoom()` in `features/timeline/geometry.ts`; both test the canonical cases R1-R16 of plan 04 §4.1, so change both together.
- `remove_ranges` (plan 03 §4.14): ranges are timeline times of the document *before* the call; edges less than one frame inside a clip on any target track snap to the clip edge until stable, then ranges that overlap, touch or are less than one frame apart merge (no slivers; DECISIONS 065), and cuts run left to right (target tracks in list order within a range) so new ids follow timeline order. Only a clip split in two gets a new id.
- **Params docstrings and `Field(description=...)` are the LLM tool descriptions.** Write them for the agent.
- Adding an operation: new module + import in `__init__.py` + table-driven tests. The API union and agent tools pick it up automatically.
- Schema-level param errors (types, ranges, colour format) surface as rule `params_invalid` with the field path; domain rules have their own codes.
- `ctx.new_id` must be the only id source, so agent saves can replay the same ids.

update_track supports output flags appropriate to each track kind even on locked tracks. These flags do not affect placement or ripple.

A5 add_clip and move_clip can atomically create a compatible track. Cross-track placement excludes the source track from destination ripple. update_text can move between overlay tracks.
