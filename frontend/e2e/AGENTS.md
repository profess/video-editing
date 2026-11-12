# e2e/

## Purpose
Playwright tests against the real running stack.

## Contents
- `global-setup.ts`: generates `../data/e2e/clip.mp4` with FFmpeg inside the backend container.
- `editor.spec.ts`: (1) create project → upload → add to timeline → split → ripple delete → undo → add text → export → download; (2) agent edit + one-click undo (runs only with `E2E_AGENT=1`, uses the real model).

## Gotchas
- Requires `docker compose up -d` first. Each test deletes the project it created.
- Not run in CI (needs the full stack and, for the agent test, the model).
