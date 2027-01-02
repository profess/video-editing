# src/document/

## Purpose
The project document (schema v2) as C++ structs, and its JSON. The structs are the schema's source of truth for the desktop app.

## Contents
- `document.hpp`: the structs, field descriptions and limits. `evals/support/document.py` repeats them in Python.
- `document_json.hpp/.cpp`: `parse_document` (JSON to document, or an error), `write_document`, `document_schema`. The only file here that includes `rfl/json.hpp`, which is slow to compile.
- `generic.hpp/.cpp`: small helpers for JSON values: `object({...})`, and `raw` for the value inside a described field.
- `timeline.hpp/.cpp`: questions about a document: finding tracks and items, their times, `AssetInfo`, and what is different about stills.
- `properties.hpp/.cpp`: how a clip plays and looks: its speed, sound and picture with defaults filled in, time in the file against time on the timeline, and cutting a piece out of a clip.
- `time_map.hpp/.cpp`: the same for clips whose speed changes or whose time stands still, runs backwards or starts again: the lines between the points of `Retime`, cutting and turning them, and what of them is heard.
- `shown_picture.hpp/.cpp`: which picture of its file a clip shows at a frame, and which moment of it, at every speed and direction. Playback and the face tools both use it.
- `effects.hpp/.cpp`: the table of effects: one row per type with its label, settings, limits, usual values and shader code; and reading an effect with its usual values.
- `sound_effects.hpp/.cpp`: the same table for the effects of a clip's sound: types, settings, limits, usual values. The filters are in `src/engine/sound/sound_chain.cpp`.
- `masks.hpp/.cpp`: a part of a picture, for a clip or one of its effects: where its areas are at a time of the source, what happens to those times in another file, and whether a mask `moves`, which doesn't go together with stabilising.
- `transitions.hpp/.cpp`: the clip before a clip, how long a transition between them may be, and whether it has an effect now.
- `canvas.hpp/.cpp`: the size of the project: how a picture fits into it, and the largest size that is allowed at a frame rate.
- `transition_kinds.hpp/.cpp`: the table of transitions: one row per type with its label, group, angle, colour, curve and shader code; and reading a transition with its usual values.
- `text_style.hpp/.cpp`: how a text looks, with usual values filled in, and `normal`, which leaves those out.
- `shapes.hpp/.cpp`: the same for the shapes of overlay tracks.
- `processing.hpp/.cpp`: what should be done to a clip's file before it is used: its fields, the text of the recipe, and which part of the file is needed (plan 29).
- `made_needs.hpp/.cpp`: which clips need such a file now.
- `rate.hpp`: a frame rate as a fraction.
- `animation.hpp/.cpp`: keyframes: the table of a clip's animated properties (limits, kinds of tracks, its constant field), and the value at a time.
- `text.hpp/.cpp`: UTF-8 to code points and back, `strip` and words, with Python's idea of white space.
- `notation.hpp/.cpp`: the readable timeline text that the agent reads and the cases expect.
- `invariants.hpp/.cpp`: `validate_document`, run after every operation as a guard against bugs.

## How it fits in
Everything else in the app depends on this; it depends on nothing in the app.

## Gotchas
- **Optional field:** `rfl::DefaultVal<Description<..., T>>`, with the description *inside*; the other way round crashes schema generation. **Required field:** a plain member. If its limit rejects an empty value (`name`), give it a valid initializer, because reflect-cpp default-constructs the struct before reading; a missing value is still an error.
- Don't use `rfl::DefaultIfMissing`: it makes every field optional.
- A clip's optional fields are absent at their default, so older projects stay as they are. Read them through `properties.hpp`, never directly. `field = {}` is ambiguous on them; write `FadeOut{}`.
- A clip with a speed stores its length (`retime.duration_ms`). `source_out_ms - source_in_ms` isn't its length: use `duration_ms(clip)`, and `source_at` and `timeline_at` for positions (D-028).
- **Only `properties` and `time_map` read `retime->points`.** A moment of the file can come twice or not at all on the timeline: `timeline_range` and `timeline_at` give the first time. Use `direction`, `constant_speed` and `has_time_map` instead of comparing `speed_percent` with 100 (D-069).
- Keyframes lie at times of the file, in that order. On a clip that runs backwards they come in the opposite one: `in_other_order` also moves the curves to the right stretches.
- An effect's setting is absent at its usual value. Read it with `values_of`, and store only what `normal` gives (D-037).
- **Once released, an effect's usual values, formula and `code` don't change, and limits only get wider:** projects don't store usual values, so a new one would change them.
- Ask `is_speed_heard` whether a speed has sound (25 to 400 %), and `sound_of(track)` for a track's volume, pan and ducking. Both are absent at their usual values.
- **A mask is measured in the file's upright picture,** in thousandths, at source times (D-063). Read it through `masks.hpp`. An area whose width is 0 isn't there; an effect with `searched` belongs to `blur_faces`, and outside that range its mask means the whole picture. `shows_unsearched` says whether a clip shows such a part.
- The shape `person` has no places at all: its outline is a video made for the clip (plan 31). It is the only area of its mask, which can only be inverted. Ask `is_person` or `has_person` before `area_at`. It never moves, and never makes a mask one that moves.
- A transition that doesn't fit stays in the document and has no effect. Ask `active_transition`, not `transition_in` (D-031).
- The angle, colour and curve of a transition are absent at their usual value, like the settings of an effect: `values_of` and `normal` in `transition_kinds.hpp`. Usual values and codes don't change once released.
- A text's style field is absent at its usual value too. Read it through `text_style.hpp`, and store only what `normal` gives. Usual values don't change once released.
- `TextItem.words` has one time for each word of `text`, from the start of the text. Whoever changes a text calls `fit_words` (`src/operations/support/text_common`), or the document becomes invalid. At most one track has `captions` (D-041).
- **Overlay tracks have two lists,** `items` (texts) and `shapes` (D-054). Code that goes through an overlay track needs `items_of` and `shapes_of`. `shapes` is absent if it is empty, so that projects without shapes stay as they are. Sizes and places of shapes are decimals, stored with two places.
- **A clip of a still has no edges** (D-053): its source range can begin below 0 and go past `duration_ms`, which is only its natural length of 5 s. Ask `source_limits(asset)`, never 0 and `duration_ms`.
- `Clip.processing` is absent if nothing is asked for: change it only with `set_processing`. It may ask for smooth slow motion that matters only below 100 %, or that this Mac can't make; `recipe_of` and `clips_with_smooth_motion` say what counts.
- A clip can need a made file without `processing`: the outline of a person. Its recipe is that of the picture and then `person=1`.
- Keyframes hold **source** ms on clips, and ms from the start on texts and shapes. A trim or split leaves a clip's keyframes alone, also those outside of it. A clip's property has a value or keyframes, never both; a text has only keyframes (D-033), and so has the scale of a shape. An effect has `amount_percent` or `amount_keyframes`, never both.
- **A new animated property is a row in `clip_properties()`** and a name in `AnimatedProperty`. The checks, the operations and the window read the table; what it does to the picture is in `src/playback/`.
- `value_at` keeps to the limits it is given, because `overshoot` goes past its last value.
- `kind` is an ordinary field on each track, not a `Tag`; with a `Tag`, generating the schema crashes.
- `Characters<Min, Max>` counts characters like Pydantic. `rfl::Size` on a string counts bytes and would reject valid emoji names.
- The parser ignores unknown fields, like the web app, so opening and saving a newer document drops them.
- Older web documents lack fields added later (`hidden`, `muted`). They load with defaults, so the written JSON has more fields than the stored one.
- Range rules (no negative time, overlaps, one-frame minimum) are invariants checked after an operation, not here, as in Python.
- reflect-cpp's errors name nested fields but not list positions (`ranges`, `start_ms`; not `ranges.0.start_ms`). `src/operations/support/params.cpp` finds the dotted path for operations.
