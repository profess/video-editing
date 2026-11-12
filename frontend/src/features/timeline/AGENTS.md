# src/features/timeline/

## Purpose
The timeline: rendering, selection, drag/trim gestures, snapping, and timeline commands.

## Contents
- `geometry.ts` (pure, tested): ms↔px, snap targets and snapping (8 px threshold, frame snapping always), ruler tick steps, `clipDrag`/`textDrag` (gesture → preview + operation group), `clipAt`, `assetHue`.
- `useDragGesture.ts`: pointer capture, click-vs-drag (3 px), live `dragPreview`, one commit on release (preview kept until the server answers).
- `TimelineItems.tsx`: `ClipBlock`/`TextBlock` (memoized, accessible buttons with trim handles).
- `Timeline.tsx`: scroll container, ruler, tracks, playhead, asset drop target (`ASSET_DRAG_TYPE`), Ctrl/⌘-wheel zoom (native non-passive listener), toolbar.
- `actions.ts`: `useTimelineActions` (split at playhead, delete/ripple delete, add text, add clip) shared by toolbar, shortcuts, and the library.

## Gotchas
- Gesture → operations mapping: drag = `move_clip`; Alt-drag = `move_clip insert=true` to the nearest clip boundary (converted to the backend's "after lifting" coordinates); edge drags = `trim_clip` (Shift = ripple). A plain head trim is `trim_clip` + `move_clip` in one group, ordered so no intermediate state overlaps.
- The client does not pre-validate overlaps; the server is authoritative and a rejected drop snaps back with its message.
