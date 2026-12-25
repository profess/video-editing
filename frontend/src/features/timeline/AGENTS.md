# src/features/timeline/

## Purpose
The timeline: rendering, selection, drag/trim gestures, snapping, and timeline commands.

## Contents
- `geometry.ts` (pure, tested; its cases are in `cases/timeline/geometry.json`, shared with the desktop app): ms↔px, snap targets and snapping (8 px threshold, frame snapping always), ruler tick steps, `makeRoom` (plan 04: preview of the make-room rule, mirroring the backend), `scrubTime` (plan 05: clamp to [0, duration], then snap to edges or frames), `clipDrag`/`textDrag` (gesture → preview + operation group), `clipAt`, `assetHue`.
- `useDragGesture.ts`: pointer capture, click-vs-drag (3 px), live `dragPreview`, one commit on release (preview kept until the server answers).
- `useScrub.ts` (plan 05): playhead scrubbing: press on the ruler (jump, then follow) or on the head (follow from the current position), pointer capture, one playhead update per animation frame, release flushes the last position; pauses playback.
- `TimelineItems.tsx`: `ClipBlock`/`TextBlock` (memoized, accessible buttons with trim handles, which are `aria-hidden` and carry `data-testid` `trim-start`/`trim-end` for e2e; `ClipBlock` renders at `shiftedStartMs` while a drag pushes it, with a short slide transition), `GhostClip` (dashed outline of a library asset being dropped; `data-start-ms`).
- `Timeline.tsx`: scroll container, ruler (scrub on press-and-drag), tracks (click empty space = one seek), playhead (click-through line; the head is a draggable, focusable `role="slider"`: ←/→ frame, Shift second, Home/End), asset drop target (`ASSET_DRAG_TYPE`; on drag-over it runs `makeRoom` with the duration from the store's `assetDrag` and shows the ghost plus pushed clips), Ctrl/⌘-wheel zoom (native non-passive listener), toolbar.
- `actions.ts`: `useTimelineActions` (split at playhead, delete/ripple delete, add text, add clip) shared by toolbar, shortcuts, and the library.

## Gotchas
- Plan 09: the timeline draws `useDisplayedDocument` (a proposal in Proposed view, labelled "Proposed (not saved)"). Then it is view-only: toolbar edit buttons disabled, drags/trims don't start (`useDragGesture` only selects), library drops ignored; `commit()` refuses anyway. The amber banner shows only for Normal agent jobs (`agentRunning`).
- Gesture → operations mapping (plan 04): drag = `move_clip make_room=true` with the **drop** time (the server applies the rule; the preview shows `makeRoom`'s result); library drop = `add_clip make_room=true`; edge drags = `trim_clip` (Shift = ripple). No Alt behaviour. A plain head trim is `trim_clip` + `move_clip` in one group, ordered so no intermediate state overlaps.
- `makeRoom` must match `backend/app/operations/placement.py`: both test plan 04's cases R1-R16; change them together. The server stays authoritative and its response replaces the preview.
- The playhead line is deliberately `pointer-events-none` so it never steals clip clicks; only the head (in the ruler row) is grabbable. Drag on empty track space is left free for a future marquee selection.
- Playhead snap targets exclude the playhead itself (`snapTargets(doc, null)`).
- jsdom has no `DragEvent`: tests set `clientX` on drag events by hand (`fireDrag` in `Timeline.test.tsx`).

A5 renders every track row. Drag hit-testing uses track and new-track zone markers. Cross-track make-room previews the destination push and leaves the source gap. R1–R16 still cover same-track placement; cross-track placement is covered in backend track-operation tests.
