# src/timeline/

## Purpose
What a gesture on the timeline means: what it hits, snapping, and turning drags into operations. Port of `frontend/src/features/timeline/geometry.ts`.

## Contents
- `snapping.hpp/.cpp`: targets, snapping to them (8 px) or to frames, ruler steps, scrubbing.
- `layout.hpp/.cpp`: where tracks and clips are in the track area, in pixels, and what is under the pointer.
- `drag.hpp/.cpp`: `clip_drag`, `text_drag` and `media_drop`: the operations of a drag, and the document after them as its preview.

## How it fits in
Plain C++. `TimelineController` in `src/app/` passes the mouse on to this. Tests share `cases/timeline/geometry.json` with the web app.

## Gotchas
- The preview comes from the real operations, so unlike in the web app there is no second version of the make-room rule.
- Items that only the preview has carry ids that start with `kPreviewId`. The lists use that to show them as outlines.
