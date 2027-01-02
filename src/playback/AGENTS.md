# src/playback/

## Purpose
What belongs on the screen and in the sound at each moment. The playback rules, used by preview and export alike.

## Contents
- `frames.hpp`: project times and frame numbers (halves go up).
- `scene.hpp/.cpp`: `scene_at`: the layers of one frame, bottom to top, which source frame each clip shows, its look, the effects that do something, and both clips during a transition: as two layers, one layer and a colour over it, or one `TransitionLayer` with both.
- `shake.hpp/.cpp`: how far a shaking picture is from its place at a frame.
- `placement.hpp/.cpp`: where a clip's picture lies on the canvas: fit, scale, position, rotation, opacity. `contain_rect` is in `src/document/canvas`, because operations need it too.
- `mask_place.hpp/.cpp`: `mask_now`: where a mask lies in the drawn picture at a moment. Null means the whole picture, no areas means nothing of it. With `person` the areas are empty too, and the outline counts instead.
- `shape_place.hpp/.cpp`: where a shape lies on the canvas, in pixels, and how much of it has grown (`reveal`).
- `audio_plan.hpp/.cpp`: which piece of which file sounds when, how fast and how loud, with fades, pan, channels and effects, and how each track and the whole are mixed. Clips that are muted or have a constant speed outside 25 to 400 % are not in it. Those with points are, with their `lines`.
- `text_layout.hpp/.cpp`: where the lines of a text go, given their measures, and where long lines are broken.
- `text_motion.hpp/.cpp`: how a text comes in and goes out, and which word is being said.

## How it fits in
Pure functions over the document: no files, no Qt. `src/engine/` and `src/export/` decode and draw what they say. Its cases are in `tests/cases/playback/`.

## Gotchas
- A clip can be on the screen before its start and after its end, during a transition. Where its file ends, its first or last picture is held (D-031).
- Look, rotation and effects are asked at the source time of the frame. An effect whose amount is 0 at that time isn't in the layer, so it costs nothing.
- Masks are asked at times limited to the file, because its first or last picture is held outside of it.
- A clip with a mask, or with an effect that is `transparent` in the table (green screen), never hides what is below: ask `covers` with the layer, not with its placement.
- Sound crossfades only between clips of audio tracks. Under a transition of the picture it changes at the cut.
- `source_from_sample` says from where on the file is heard without a break: clips that were only split go on. An echo may repeat sound from there on, never what was cut off or muted.
- `motion_at` says how a clip plays now: its speed, whether it runs backwards, and the round of a loop. Each round counts frames from its own start, so a jump never shows a picture from between.
- It only calculates. Playing, decoding and drawing is `src/engine/`; the playhead of the window is `src/app/editor/playback`.
- Called `planner/` until D-026; older plans use that name.
- Layers are called `SceneLayer`, because `Layer` is a part of the footage index.
- A text appears at the nearest frame, which can begin before its start. Times before the start count as 0, or the first word would flash without its highlight.
- `TextLayer.word` is set only if that word looks different. Otherwise the drawer would paint the same image for each word.
- In a dissolve the old clip stays whole below the new one. If the new one is a still that isn't opaque, it fades out instead, or it would show through to the end.
- A transition with a `code` needs both pictures at once, so it is one `TransitionLayer` (D-P27-1). Its `progress` has the curve in it already.
- A shape that grows is whole in its last frame, not after it.
- Change a rule together with its case.
