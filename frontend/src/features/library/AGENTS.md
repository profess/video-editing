# src/features/library/

## Purpose
Media library: upload videos (and audio-only files), place them on the timeline, and show each asset's footage index status.

## Contents
- `useUploads.ts`: upload queue (3 in parallel) with progress via `uploadAsset`; `uploadErrorMessage` maps 413/415 to plain language.
- `LibraryPanel.tsx`: dropzone + file picker, progress rows, asset rows (drag source using `ASSET_DRAG_TYPE`, "Add to timeline" button, index badge). Video rows show a video icon and `size · fps`; audio-only assets (`has_video: false`, plans/07-a2 §2.2) a music icon and "audio only".
- `indexState.ts`: pure `indexState(analysis)` (`failed` if any layer failed, else `indexing` if any is pending/running, else `indexed`; `skipped` counts as done) and `describeIndex()` for the tooltip/label.
- `IndexBadge.tsx`: "Indexing…" / "Indexed" / "Index failed" badge with a per-layer tooltip, and a Retry button on failure (`POST /assets/{id}/analyze`, then refetch the assets).

## Gotchas
- Asset rows set the editor store's `assetDrag` on drag start (and clear it, plus any ghost preview, on drag end): browsers hide drag data until drop, so the timeline reads the duration for its make-room preview from there (plan 04).
- The badge updates by polling: `useAssets` (in `editor/model`) refetches every 2 s while any asset has a pending/running layer (plans/03 §4.10).
- Audio-only assets can be dragged like videos, but the backend rejects them on the video track (`asset_has_no_video`, toasted by `reportEditError`); placing them on audio tracks comes with A5's timeline. The file picker still accepts `video/*` only (plan 08 decides accepted formats).
- The agent can still be used while indexing; it says what it could not see.
