# src/features/

## Purpose
Vertical feature slices. Each folder owns its components, hooks, and pure logic, and exposes a small `index.ts`.

## Contents
- `projects/`: projects page, create/delete, backend health indicator.
- `editor/`: the editor page (layout, top bar, shortcuts) and **`editor/model/`**, the shared editor model every other editor feature uses.
- `library/`: uploads and the asset list (drag source for the timeline).
- `timeline/`: ruler, tracks, clip/text blocks, gestures, toolbar, timeline commands.
- `preview/`: shared compositor canvas, exact paused proxy decoding, and pooled AudioContext playback.
- `inspector/`: property forms for the selection.
- `agent/`: natural-language panel (Normal / Plan modes, plan 09), job progress, the proposal review card (Apply / Revise / Discard), one-click undo of agent edits.
- `history/`: history popover and query.
- `export/`: export dialog, progress, downloads.

## How it fits in
Import other features only via their `index.ts`, or `@/features/editor/model` (lint-enforced). The editor page composes the rest; nothing imports the page except the router.
