# src/features/editor/

## Purpose
The editor page and the shared editor model.

## Contents
- `EditorPage.tsx`: keyed by project id (fresh UI state per project); resizable layout (library | preview | inspector/agent tabs, timeline below); top bar (undo/redo, history, shortcuts, export); global shortcuts (←/→ step frames, except when a slider such as the playhead head has focus: it handles its own arrows). The agent tab is force-mounted so its conversation and polling survive tab switches.
- `ShortcutsDialog.tsx`: the `?` shortcuts list.
- `model/store.ts`: Zustand UI store: selection, playhead, playing, zoom (`pxPerSecond`), snapping, `dragPreview` (clip with `others` pushed aside / text / library `asset` ghost), `assetDrag` (the library asset being dragged), `agentRunning`.
- `model/project.ts`: `useProject`, `useProjectDocument`, **`useEditProject` (the only edit path)**, `useUndoRedo`, `reportEditError`.
- `model/assets.ts`, `model/jobs.ts`: asset list (polls every 2 s while any footage index or derived media layer is building); job polling (`useJob`, 1 s while queued/running) and project jobs.
- `model/index.ts`: the public model API (`@/features/editor/model`).

## How it fits in
`index.ts` exports only `EditorPage` (for the router). All features import `@/features/editor/model`.

## Gotchas
- Edits, undo, and redo share one TanStack mutation **scope** per project, so they run strictly in sequence and each reads the latest cached `version` as `base_version` at execution time.
- `409 version_conflict` refetches the project and toasts; `422` toasts the backend message, except `asset_has_no_video` (an audio-only file dropped on the video track), which gets a plain-language toast until audio tracks reach the timeline (plans/07-a2 §2.2). `commit()` resolves to `null` on failure (already reported).
