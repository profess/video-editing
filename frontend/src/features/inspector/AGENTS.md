# src/features/inspector/

## Purpose
Property forms for the selected clip or text item; project facts when nothing is selected.

## Contents
- `fields.tsx`: `TimeField` (accepts `m:ss.mmm` or seconds, snaps to frames, commits on blur/Enter, Esc reverts), `ReadOnlyField`.
- `Inspector.tsx`: clip (timeline start → `move_clip`; source in/out → `trim_clip` with a ripple switch) and text (content, start, duration, size, position, colour, background → `update_text`).

## Gotchas
- Reads `useDisplayedDocument`; in Proposed view (plan 09) it shows the proposed item's values with every input disabled / read-only.
- Every field commits once (blur, Enter, slider release), so each change is one undo step.
- Local drafts adopt server changes during render (the "adjust state while rendering" pattern), not in effects.

Selection resolves clip and text IDs across every track.
