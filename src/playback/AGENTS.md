# src/playback/

## Purpose
What belongs on the screen and in the sound at each moment. The playback rules, used by preview and export alike.

## Contents
- `frames.hpp`: project times and frame numbers (halves go up).
- `scene.hpp/.cpp`: `scene_at`: the layers of one frame, bottom to top, which source frame each clip shows, its look, the effects that do something, and both clips during a transition.
- `shake.hpp/.cpp`: how far a shaking picture is from its place at a frame.
- `placement.hpp/.cpp`: where a clip's picture lies on the canvas: fit, scale, position, rotation, opacity.
- `audio_plan.hpp/.cpp`: which piece of which file sounds when, and how loud, with fades. Clips that are muted or have a speed are not in it.
- `text_layout.hpp/.cpp`: where the lines of a text go, given a function that measures them.

## How it fits in
Pure functions over the document: no files, no Qt. `src/engine/` and `src/export/` decode and draw what they say. Its cases are in `tests/cases/playback/`.

## Gotchas
- A clip can be on the screen before its start and after its end, during a transition. Where its file ends, its first or last picture is held (D-031).
- Sound crossfades only between clips of audio tracks. Under a transition of the picture it changes at the cut.
- It only calculates. Playing, decoding and drawing is `src/engine/`; the playhead of the window is `src/app/editor/playback`.
- Called `planner/` until D-026; older plans use that name.
- Layers are called `SceneLayer`, because `Layer` is a part of the footage index.
- Change a rule together with its case.
