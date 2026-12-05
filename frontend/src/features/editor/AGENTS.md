# src/features/editor/

## Purpose
The editor page and the shared editor model.

## Contents
- `EditorPage.tsx`: keyed by project id (fresh UI state per project); resizable layout (library | preview | inspector/agent tabs, timeline below); top bar (undo/redo, history, shortcuts, export); global shortcuts (←/→ step frames, except when a slider such as the playhead head has focus: it handles its own arrows). The agent tab is force-mounted so its conversation and polling survive tab switches.
- `ShortcutsDialog.tsx`: the `?` shortcuts list (incl. Shift+Tab: agent mode, in the request box).
- `viewOnly.test.tsx`: plan 09's Proposed view: every edit path (timeline drag, S, ⌘Z, library drop) sends nothing; switching pauses, clamps, clears a missing selection.
- `model/store.ts`: Zustand UI store: selection, playhead, playing, zoom (`pxPerSecond`), snapping, `dragPreview` (clip with `others` pushed aside / text / library `asset` ghost), `assetDrag` (the library asset being dragged), `agentRunning` (Normal agent job: timeline banner), `agentJobActive` (any agent job: single flight), and the agent review (plan 09): `reviewView` (`current` / `proposed`), `openReviewJobId`, `reviewOwnerJobId`, `applyingJobId`.
- `model/project.ts`: `useProject`, `useProjectDocument`, **`useEditProject` (the only edit path)**, `useUndoRedo`, `reportEditError`, `editScope`; the view-only guard (`VIEW_ONLY_MESSAGE`).
- `model/agentResult.ts`: `agentResultOf(job)` (the only way to read agent results: no `kind` → `applied`; unknown proposal format → `proposal_unsupported`), `reviewableProposal`, `reviewStatus` (`applied` / `out_of_date` / `behind` / `current`), `SUPPORTED_PROPOSAL_FORMATS` (change with the backend's).
- `model/diffDocuments.ts`: pure `diffDocuments(before, after)` for the review's changes list (created / removed / changed / moved by id, track label, hidden-track tag via `isTrackShownOnTimeline`); table-tested.
- `model/review.ts`: `useDisplayedDocument` (the proposal's `document_after` in Proposed view, else the saved document), `useIsProposedView`, `useDisplayedSourceSync` (mounted once in `EditorPage`: pause, clamp, drop a missing selection when the displayed source changes), `settleOnDocument`, `closeAppliedReview`, `useApplyProposal`.
- `model/uploadRules.ts`: session-cached rules used by the library; uploads fall back to server validation if the request fails.
- `model/assets.ts`, `model/jobs.ts`: asset list (polls every 2 s while any footage index or derived media layer is building); job polling (`useJob`, 1 s while queued/running) and project jobs.
- `model/index.ts`: the public model API (`@/features/editor/model`).

## How it fits in
`index.ts` exports only `EditorPage` (for the router). All features import `@/features/editor/model`.

## Gotchas
- Edits, undo, and redo share one TanStack mutation **scope** per project, so they run strictly in sequence and each reads the latest cached `version` as `base_version` at execution time.
- **View-only Proposed view (plan 09 §4.3):** while `reviewView === 'proposed'`, `commit()` resolves to `null` and undo/redo send nothing, with the toast "Switch to Current (agent panel) to edit". Every edit path goes through these two.
- **Named exception to "all edits go through `commit()`":** `useApplyProposal` (`POST /jobs/{id}/apply`) sends no operations; it asks the server to replay a stored, reviewed proposal. It runs in the same mutation scope as edits (so after any queued manual edit), is allowed in Proposed view, writes the returned `applied_version` into the cached job, then waits for the project refetch before closing the review.
- Timeline, preview, inspector, transport and playback shortcuts read `useDisplayedDocument`; export and history use the saved project.
- `409 version_conflict` refetches the project and toasts; `422` toasts the backend message, except `asset_has_no_video` (an audio-only file dropped on the video track), which gets a plain-language toast until audio tracks reach the timeline (plans/07-a2 §2.2). `commit()` resolves to `null` on failure (already reported).

Solo track IDs are transient editor store state and reset on editor entry.
