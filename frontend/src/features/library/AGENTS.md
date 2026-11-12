# src/features/library/

## Purpose
Media library: upload videos and place them on the timeline.

## Contents
- `useUploads.ts`: upload queue (3 in parallel) with progress via `uploadAsset`; `uploadErrorMessage` maps 413/415 to plain language.
- `LibraryPanel.tsx`: dropzone + file picker, progress rows, asset rows (drag source using `ASSET_DRAG_TYPE`, "Add to timeline" button).
