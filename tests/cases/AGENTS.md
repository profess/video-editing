# tests/cases/

## Purpose
Case tables: what an edit, a gesture or a moment must give. Most come from the web app, which had to pass the same files. Plans 01 to 09 that a `description` names are at the tag `web-final`.

## Contents
- `operations/`: run by `operation_cases_test.cpp`, one file per family: `operations.json` (clips and texts, validation, the one-frame minimum), `sync_lock.json`, `make_room.json`, `remove_ranges.json`, `tracks.json`, `audio_tracks.json`, `properties.json`, `place_clips.json`, `transitions.json`, `keyframes.json`, `effects.json`, and for plan 22 `roll_slip_slide.json`, `copy_items.json`, `replace_clip.json`, `close_gaps.json`, `join_clips.json`, `copy_properties.json`, `overwrite.json`, and for plan 23 `captions.json`, `text_words.json`, `set_text_style.json`, `split_text.json`, `join_texts.json`, `replace_in_texts.json`, and for plan 24 `stills.json`, `shapes.json`, and for plan 25 `sound_effects.json`, and for plan 26 `resize_project.json`, and for plan 28 `masks.json`, `changing_effects.json`, and for plan 29 `processing.json`, `steady_masks.json`, and for plan 31 `persons.json`.
- `timeline/geometry.json`: snapping, ruler steps, scrubbing and drags; run by `timeline_test.cpp`.
- `playback/`: `scene_at.json`, `audio_plan.json`, `fit_text.json`, `placement.json`, `transitions.json`; run by `playback_test.cpp`.

## Format of `operations/`
Each file is `{"description": ..., "cases": [...]}`. A case has:
- `id`: its name in the test output.
- `document`: a project document without fields that have their default value; `kind` is always there.
- `assets`: by asset id, what an operation knows about a file.
- `can_smooth_motion`: optional; whether this Mac can make smooth slow motion, else false.
- `operations`: `[{"name": ..., "params": {...}}]`, applied in order.
- Either `expect` or `reject`:
  - `expect`: `tracks` (notation per track, such as `[c1 0s-10s a1@0s] [gap 10s-15s]`; tracks not named aren't checked), optionally `properties` (by the id of a clip, text or shape, those that aren't at their default, as the agent sees them), `texts` (by id, fields of a text or shape as it is saved, by dotted path such as `style.bold`; `null` if it must be absent), `layout` (`id:kind:name` of every track, bottom to top), and `created_ids` (all new ids, in order).
  - `reject`: `op_index`, `rule`, and `field` (a dotted path such as `ranges.0.start_ms`, or `null`).

## How it fits in
Add a case here for every new operation or rule. What a table can't express goes in the suites one folder up.

## Gotchas
- New ids are `n1`, `n2`, … in the order in which the operations ask for them, so that order is part of what is tested.
- Notation is compared exactly: hyphens, single spaces.
- Never write the app's output into a case ([tests/AGENTS.md](../AGENTS.md)).
