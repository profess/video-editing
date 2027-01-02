# src/operations/

## Purpose
Every edit as a pure function over the project document, registered by name with a typed params struct (began as a port of the web app's; plan 12, D10 step 3).

## Contents
- `operation.hpp`: the types: `EditContext` (assets, id source, actor), `OperationError`, `OperationSpec`.
- `registry.hpp/.cpp`: the list of operations; `apply_operation` (edits a copy, then checks invariants) and `run_read_tool`.
- `specs.hpp`: declares one `<name>_spec()` per operation, for the registry.
- `apply_group.hpp/.cpp`: several operations as one edit, and replaying recorded ones with their ids.
- `ids.hpp/.cpp`: new ids.
- `describe.hpp/.cpp`: operations, errors and times in plain words, for the user.
- `compare.hpp/.cpp`: what differs between two documents, for reviewing a proposal (the web app's `diffDocuments.ts`).
- **`edits/`**: one module per operation, and the read tools.
  - `add_clip`, `move_clip`, `trim_clip`, `split_clip`, `delete_clip`, `remove_ranges`: the clip operations, one file each.
  - `set_clip_properties`: speed, volume, mute, fades, picture; for many clips at once.
  - `retime_clip`: how time runs in a clip: ramps, backwards, freezes, loops, an exact length (D-069).
  - `place_clips`: many clips at once, for an edit to music. It never moves anything.
  - `set_transition`, `set_keyframes`: how clips come in, and values that change over time. The description of `set_transition` is made from the table in `src/document/transition_kinds.cpp`.
  - `set_effects`: the list of effects of many clips: add, replace, remove. Its description is made from the table in `src/document/effects.cpp`.
  - `set_sound_effects`: the same for the effects of the sound. `set_master_volume`: the volume of the whole video.
  - `set_processing`: what should be done to the files of clips, such as stabilising (plan 29).
  - `set_mask`: shows only a part of clips' pictures, or limits one of their effects to it. The shape `person` is everybody in a video.
  - `roll_slip_slide`: three corrections of a cut that keep the length of the edit, as one operation with a mode (D-039).
  - `copy_items`: copies clips, texts and shapes by id, for duplicate, paste and the agent (D-038).
  - `replace_clip`, `close_gaps`, `join_clips` (undoes a split), `copy_properties`: one file each.
  - `resize_project`: another size for the whole project; clips that filled the picture fill it again, and font sizes follow (D-056).
  - `add_text`, `update_text`, `delete_text`: the text operations.
  - `shapes.cpp`: `add_shape`, `update_shape`, `delete_shape`.
  - `add_captions`: puts given captions on the caption track, up to 500 at a time.
  - `set_text_style`: the look of many texts, or of a whole track. `split_text`, `join_texts`: between words, with their times.
  - `replace_in_texts.cpp`: also `find_texts`, which reads.
  - `tracks.hpp/.cpp`: the track operations, and creating a track while placing a clip.
  - `read_tools.cpp`: the read-only tools the agent calls.
- **`support/`**: what several operations share.
  - `params.hpp/.cpp`: flattens the schema generated from a params struct, and checks and converts params against it and fills in defaults.
  - `make_spec.hpp`: builds an `OperationSpec` from a params struct and a function. Only operation modules include it (slow to compile).
  - `common.hpp/.cpp`: lookups (`find_clips` for operations on many clips), lock, overlap and duration checks, and the sync-lock `ripple`.
  - `placement.hpp/.cpp`: `make_room`, the rule for placing a clip without overlap, and what `add_clip` and `place_clips` check about a new clip.
  - `cut_range.hpp/.cpp`: takes a range of time out of one track without moving anything, for `overwrite` in `add_clip` and `move_clip`.
  - `effect_choice.hpp/.cpp`: which effect of a clip is meant by a type and a place in the list.
  - `properties_view.hpp/.cpp`: a clip's properties that aren't at their default, as the agent sees them.
  - `effect_list.hpp`: what both lists of effects share: checking settings against the table, changing the lists, describing the types.
  - `steady.hpp/.cpp`: `check_steady`: a clip is stabilised or has masks that move, never both (plan 29 §4.8a). Called at the end of the operations that could make the pair.
  - `processing_common.hpp/.cpp`: which processing fits which clip. `copy_properties` and `replace_clip` leave out what doesn't fit, and `set_processing` refuses it.
  - `person_mask.hpp/.cpp`: `check_person` refuses a photo with a person in a mask, also of an effect that is switched off. Every operation that gives a clip a mask, effects or another file calls it.
  - `text_common.hpp/.cpp`: the two style patches, checks of a text, and `fit_words`, which keeps word times right when a text changes.

## How it fits in
Depends on `src/document/` only. The agent and `src/project/` use `registry.hpp`. The agent's tool definition is made from a spec's `params_schema` (`src/agent/tools/tools.cpp`).

## Adding an operation
Write one module in `edits/` with a params struct, a function and `<name>_spec()`; declare it in `specs.hpp`, list it in `registry.cpp` and `CMakeLists.txt`, and add cases to `tests/cases/operations/`.

## Gotchas
- Keyframes are in source time. An operation that shows another part of the source calls `shift_keyframes`, or the animation moves on the timeline. It also shifts those of the effects' amounts.
- `set_effects` changes only settings: an effect keeps its mask and its keyframes. An amount for an effect that has keyframes is refused (`amount_is_animated`); only `set_keyframes` with `effect_amount` changes or ends them. With `replace`, `was` says which present effect an entry is; the window always sends it. `add` and `remove` leave alone an effect whose mask has `searched`, or a face would be seen; `was` may change such an effect between `blur` and `pixelate`.
- `searched` of `set_mask` is only for the app's own planned edits. The model doesn't see it, and a call with it is refused (`src/agent/`).
- An operation that puts another file into a clip calls `forget_clip_mask_times` and `forget_effect_mask_times`.
- **Two style patches:** `add_text` and `update_text` have the short one. Only `set_text_style` and `add_captions` have the one with all fields, because every tool's schema is sent with each request. The model sees its fields only in `set_text_style` (D-052).
- In the full patch an `outline_color` alone also makes an outline of 8 percent, if there is none. Models often forget the width.
- The same with shapes: `outline_color` or `filled: false` alone makes an outline of 1 percent, or nothing would be seen of it.
- `EditContext.can_smooth_motion` says what this Mac can. Only switching smooth slow motion **on** is refused; `replay_group` sets it to true, because what it repeats was checked before.
- A text or shape without a track goes to `usual_overlay_track`: the topmost one above the main track. Without one `add_shape` makes one, and `add_text` refuses.
- A still has no speed, and nothing that reads its file's length as a limit: `check_kind` in `set_clip_properties`, `source_limits` everywhere else.
- Texts don't move on or off the caption track (`caption_track`), and a new text without a track never lands there: the next `add_captions` empties it.
- `rule` codes and `field` paths (`ranges.0.start_ms`) are a contract with the agent. Don't rename them.
- Ask `context.new_id()` for ids in the order that the cases expect.
- Rules that span fields go in the params struct: static `check_item(op, path, item)` for a list item, `check(op)` for the whole. This keeps errors in the web app's order, so both name the same `field` (D-003).
- References from `find_clip`, `require_track` and similar die when tracks or items are added or removed.
- To cut or trim a clip use `piece` and `set_source_range` (`src/document/properties.hpp`): they keep the speed, the lengths and the fades right.
- Clips with points: an operation that reads `source_in_ms` or `source_out_ms` as the edges of a clip refuses them with `check_no_time_map`. `trim_clip` takes `new_start_ms` and `new_end_ms` for them.
- An `InvariantViolation` means a bug in an operation. The edit is refused and the document stays as it was.
- `remove_ranges` snaps range edges to clip edges and merges ranges less than one frame apart, so it never leaves a piece shorter than a frame (DECISIONS 065).
