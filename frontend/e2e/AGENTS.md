# e2e/

## Purpose
Playwright tests against the real running stack.

## Contents
- `global-setup.ts`: generates `../data/e2e/clip.mp4` with FFmpeg inside the backend container, then runs `python -m tests.support.make_e2e_media /data/e2e` (frame-numbered `numbered-30/-2997/-vfr/-60.mp4`, `preview-blue.mp4`, `preview-music.m4a`; existing files are kept). `inBackend()` honours `E2E_COMPOSE_PROJECT` and `E2E_COMPOSE_OVERRIDE` for an isolated stack.
- `editor.spec.ts`: (1) create project → upload → add to timeline → split → ripple delete → undo → add text → export → download; (2) drop a library clip onto a clip: it makes room, is selected, and undoes in one step (plan 04); (3) drag the playhead head: it follows during the drag and lands at about 3 s (plan 05); (4) agent edit + one-click undo; (5) Plan mode (plan 09): propose a cut, view and scrub the proposed timeline with the saved version unchanged, Apply, then undo (4 and 5 run only with `E2E_AGENT=1`, they use the real model).
- `demo.spec.ts` (plan 11 §4.3, `E2E_AGENT=1` only; skipped if `data/eval/talk.mp4` or `broll.mp4` is missing): the whole demo S1–S7 with the `DEMO.md` prompts: upload and wait until indexed, Plan-mode cleanup reviewed in Proposed/Current and applied, one-click Undo + header Redo, B-roll on an upper row, title at 0:00, drag the last main clip's `trim-end` handle left, export and compare the MP4's video-stream duration (ffprobe in the backend) with the transport's total within one frame. Durations come from the transport's "current / total" text. 60-minute test timeout.

## Gotchas
- Clip trim handles are `aria-hidden`; locate them by `data-testid` `trim-start` / `trim-end` inside the clip button.
- Requires `docker compose up -d` first. Each test deletes the project it created.
- Not run in CI (needs the full stack and, for the agent test, the model).

- `preview.spec.ts` (plan 07-a4 §5): V1 exact paused frames for 30, 29.97 and VFR proxies (oracle: the downloaded proxy decoded with FFmpeg; seeks, both sides of a split at 1 s, the last frame) with V5 seek latency, and V3 drag scrubbing on the 30 fps clip; V8 pending/late-joining audio with gains; V2 preview-to-export pixel parity; V4 two-layer 60 fps playback coverage and drift. `bars()` reads the 16 frame-number bars from the canvas.
- Isolated run (no dev database): `docker compose -p <name> -f docker-compose.yml -f <override without host ports> up -d --build`, a host Vite on another port (`API_PROXY_TARGET=http://127.0.0.1:<port> npx vite --port 5174`), then `E2E_BASE_URL=http://localhost:5174 E2E_COMPOSE_PROJECT=<name> E2E_COMPOSE_OVERRIDE=<override> npm run e2e`.

The editor browser suite covers a cross-track drag and one-step undo across the source and destination rows.
