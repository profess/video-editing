# src/planner/

## Purpose
What belongs on the screen and in the sound at each moment. Port of the web app's `compositor/src/`, used by preview and export alike.

## Contents
- `frames.hpp`: project times and frame numbers (halves go up).
- `scene.hpp/.cpp`: `scene_at`: the layers of one frame, bottom to top, and which source frame each clip shows.
- `audio_plan.hpp/.cpp`: which piece of which file sounds when.
- `text_layout.hpp/.cpp`: where the lines of a text go, given a function that measures them.

## How it fits in
Pure functions over the document: no files, no Qt. `src/engine/` and `src/export/` decode and draw what they say. Tests share `compositor/cases/*.json` with the web app.

## Gotchas
- Layers are called `SceneLayer`, because `Layer` is a part of the footage index.
- Change a rule in `compositor/` and here together, with its case.
