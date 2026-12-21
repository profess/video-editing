# src/footage/

## Purpose
The footage index: what is in each media file (silences, words, shots with captions), and where that lies on the timeline. Port of `backend/app/domain/footage.py`.

## Contents
- `footage.hpp/.cpp`: the data of each layer, `Layer<Data>` with its status, `FootageIndex`, and `map_to_timeline`.
- `frame_source.hpp`: `FrameSource`, the interface through which the agent gets frames. `src/media/` implements it.

## How it fits in
`src/analysis/` makes the index and `src/agent/` reads it. Depends on `src/document/` only.

## Gotchas
- The index holds **source** ms. Only `map_to_timeline` turns them into timeline ms.
- A word belongs to a clip if its midpoint is inside. Its times are then limited to the clip, as `remove_ranges` rejects a time before 0 (DECISIONS 066).
- Unlike in the web app, captions are a layer of their own in the stored JSON; `map_to_timeline` joins them to the shots.
