# src/footage/

## Purpose
The footage index: what is in each media file (silences, words, shots with captions), and where that lies on the timeline. Port of `backend/app/domain/footage.py`.

## Contents
- `footage.hpp/.cpp`: the data of each layer, `Layer<Data>` with its status, `FootageIndex`, and `map_to_timeline`.
- `tokens.hpp/.cpp`: text as comparable words, and which words are fillers.
- `search.hpp/.cpp`: finds speech and shots in every file of the project, one file's footage in source times (plan 14 §4.2).
- `layer_state.hpp/.cpp`: how far a layer is, as the agent is told.
- `edit_issues.hpp/.cpp`: likely mistakes on a timeline (cut words, slivers, gaps, text after the picture), and which of them an edit made (§4.3).
- `retakes.hpp/.cpp`: lines that were said more than once, and what to cut (§4.6). Only `editor-cli` uses it until a recording has passed the test in the plan.
- `frame_source.hpp`: `FrameSource`, the interface through which the agent gets frames. `src/media/` implements it.

## How it fits in
`src/analysis/` makes the index and `src/agent/` reads it. Depends on `src/document/` only.

## Gotchas
- The index holds **source** ms. Only `map_to_timeline` turns them into timeline ms. `search.hpp` stays with source ms on purpose: a file that isn't on the timeline has no other.
- A layer that is still being made can have data: `available()` gives it, `ready()` only complete ones. `covered_ms` says how far a transcript goes.
- A silence only means below -35 dB. Quiet speech can lie inside one.
- A word belongs to a clip if its midpoint is inside. Its times are then limited to the clip, as `remove_ranges` rejects a time before 0 (DECISIONS 066).
- Unlike in the web app, captions are a layer of their own in the stored JSON; `map_to_timeline` joins them to the shots.
