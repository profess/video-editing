# src/timeline/

## Purpose
What a gesture or a command on the timeline means: what it hits, snapping, and turning drags and commands into operations. Began as a port of the web app's.

## Contents
- `snapping.hpp/.cpp`: targets, snapping to them (8 px) or to frames, ruler steps, scrubbing.
- `layout.hpp/.cpp`: where tracks and clips are in the track area, in pixels, and what is under the pointer: `hits_at` gives all items there, the one that a click means first.
- `drag.hpp/.cpp`: `clip_drag`, `text_drag`, `shape_drag` and `media_drop`: the operations of a drag, and the document after them as its preview. `trim_to` moves one edge of a clip to a time; `clip_drag` and the commands share it.
- `quick_edits.hpp/.cpp`: the operations of the commands in the menus and on the keys (trim to the playhead, roll, slip, slide, join, paste properties, delete several; split, join and paste also for texts; delete, copy and paste properties also for shapes). No operations means that the command isn't possible now.
- `picture_place.hpp/.cpp`: from a clip's own picture to the canvas and back, for dragging a mask on the preview.

## How it fits in
Plain C++. `TimelineController` in `src/app/` passes the mouse on to this. `EditorSession` asks `quick_edits` for its commands. The cases of the drags are in `tests/cases/timeline/geometry.json`.

## Gotchas
- Items of an overlay track can lie over each other. The rows are drawn in the same order as `hits_at` ranks them (`shapes_back_to_front`): change both together.
- Commands work on frames, but a slide is calculated from the frame the clip should start on, not by adding a rounded frame: thirty steps are exactly half a second.
- Trimming to the playhead closes the gap only on the main track. On other tracks that would move the main video or be refused.
- The preview comes from the real operations, so unlike in the web app there is no second version of the make-room rule.
- A trim at a speed is calculated in the file's time. An edge that comes back to where it was gives no operation, or rounding would shift the clip.
- A clip with points is trimmed by the timeline, and a drag only makes it shorter.
- Items that only the preview has carry ids that start with `kPreviewId`. The lists use that to show them as outlines.
