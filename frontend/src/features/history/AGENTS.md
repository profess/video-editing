# src/features/history/

## Purpose
Edit history (undo groups) for the open project.

## Contents
- `useHistory.ts`: `GET /projects/{id}/history` (invalidated after every edit).
- `HistoryPopover.tsx`: newest-first list, You/Agent badges, undone groups dimmed.
