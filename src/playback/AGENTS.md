# src/playback/

## Purpose
What belongs on the screen and in the sound at each moment. The playback rules, used by preview and export alike.

## Contents
- `frames.hpp`: project times and frame numbers (halves go up).
- `scene.hpp/.cpp`: `scene_at`: the layers of one frame, bottom to top, and which source frame each clip shows.
- `audio_plan.hpp/.cpp`: which piece of which file sounds when.
- `text_layout.hpp/.cpp`: where the lines of a text go, given a function that measures them.

## How it fits in
Pure functions over the document: no files, no Qt. `src/engine/` and `src/export/` decode and draw what they say. Its cases are in `tests/cases/playback/`.

## Gotchas
- It only calculates. Playing, decoding and drawing is `src/engine/`; the playhead of the window is `src/app/editor/playback`.
- Called `planner/` until D-026; older plans use that name.
- Layers are called `SceneLayer`, because `Layer` is a part of the footage index.
- Change a rule together with its case.
