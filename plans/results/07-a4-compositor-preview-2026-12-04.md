# A4 implementation verification

Implementation baseline `9e04687` includes completed A2 and A4.0. The verification stack uses an isolated MySQL volume and renderer with `EXPORT_RENDERER=compositor`.

- Frontend check passed with 147 tests and the production build passed.
- Compositor check passed with 41 tests, including the faststart sample-table and byte-window comparisons.
- Renderer check passed with 22 tests.
- The five existing Python renderer parity cases passed using the shared whole-file reader.
- Playwright passed exact paused pictures for normalized 30 fps, 29.97 fps, and variable-rate proxies, plus pending and late-joining audio behavior.
- Existing editor upload/edit/undo/download, drag placement, and scrub passed. Live LLM testing is opt-in.
- Chromium preview/export upper-and-lower track pixel comparison passed with the A2 channel tolerance of 16. The same browser test separately verifies that yellow title pixels appear in both preview and export and checks aggregate glyph coverage.
- The two-layer 60 fps Chromium run covered 119 of 120 frames (99.2%) with a median one-frame drift. This also exercises the 1×1 hidden element policy.
- Warm end-to-end paused seek medians were 76.7 ms (30 fps), 108.9 ms (29.97 fps), and 88.1 ms (VFR), including the Playwright UI interaction. Each was within the 150 ms target.
- Complete Chromium run: nine passed, one live-model test skipped. A separate audio smoke rerun verified master and element gains during playback and after Pause.

Remaining verification is browser fallback beyond Chromium, exhaustive integration coverage for buffering and early EOF. The staged canvas and snapped frame transitions have deterministic unit coverage. A proxy rebuild invalidates cached inputs if its status or facts change observably. A same-facts rebuild that begins and finishes between polls has no backend revision token and may retain cached bytes until reopening the preview.

## Completion pass (2026-12-05)

Audit of the implementation against every section of the spec, after plan 09 (agent plan mode) landed in the same tree. Structural differences are recorded in the spec's new §4.8; none changes behaviour.

### Gaps found and closed

| Gap | Closed by |
|---|---|
| Buffering and early-EOF integration coverage (V10) | `frontend/src/features/preview/engine.test.ts`: the real `PreviewEngine` with a fake AudioContext, fake media elements, and manual animation frames. Startup hold; a stall under 100 ms does not hold, over 100 ms freezes the clock, mutes the master, pauses elements; release re-aligns the element to the held time (not 0); a proxy that ends 200 ms before a cut neither holds the clock nor re-seeks nor restarts; at 992 ms (frame 60) scene, pool, and gain all switch to the second clip; the end stops at the document end; Pause mutes and pauses. Mutation-checked: dropping the `ended` exclusion from readiness, or letting an ended element run, fails the test. |
| Spec's pure `drift.ts` and `stall.ts` units (D10, D8, D17) were inline | Extracted `driftAction` and `stallDecision`, used by `elementPool.ts` and `engine.ts`; table tests in `planning.test.ts`. |
| Pool plan tests for continuous runs, the 6-element cap/overflow, and preload order (D11) | `planning.test.ts`. |
| Availability tables (before the list loads, failed, missing; lower layer stays visible) | `planning.test.ts`. |
| `Preview.test.tsx` (§4.6) missing | Added: one labelled canvas, per-asset status beside it, transport keeps unavailable clips' time, no `<video>`/`<audio>` while paused. |
| V1 "both sides of a cut" and V3 decoded-frame scrubbing were not exercised | `preview.spec.ts` now splits the clip at 1 s and checks frames 30 and 29 with the oracle; on the 30 fps clip a playhead drag changes `data-frame` mid-drag and the released frame matches the oracle. |
| `make_numbered_clip` lacked `size`/`audio` and its unit test with `read_frame_number` (§4.6) | Added both helpers and `backend/tests/media/test_numbered_clip.py` (frames 0, 1, 2, 255, 1000 at 30, 29.97 and VFR). |
| Same-facts proxy rebuild between polls | Not required by the spec (§4.5 invalidates on a change of facts). Documented as a known limitation: spec §4.8, DECISIONS 042, preview AGENTS.md. |
| Overflow placeholder used the system sans-serif | Now asks for DejaVu Sans first. |
| V1 e2e race | Under load the asset list arrived after the first seek: the preview correctly drew the clip as preparing (black, bars read 0) while `data-frame` advanced. The test now waits for the asset list before reading bars. |

### Runs (all offline: the e2e backend had `NRP_BASE_URL` pointed at a closed local port)

| Check | Result |
|---|---|
| Backend (Docker, isolated MySQL `editor_test_a4`): ruff, mypy, pytest | clean; 538 passed (535 before + 3 numbered-clip tests), renderer parity 5/5 included |
| `npm run check -w frontend` | 258 tests in 19 files; tsc, oxlint, prettier clean |
| `npm run build -w frontend` | passed |
| Compositor / renderer checks | 41 / 22 tests |
| Playwright, isolated stack, `--workers 1`, `--repeat-each 2` | 18 passed, 4 skipped (agent tests without `E2E_AGENT`) |
| V5 warm paused seek medians | 73.7 ms (30 fps), 141.7 ms (29.97 fps), 81.0 ms (VFR); budget 150 ms |
| V4 | coverage 99.2 %, median drift 1 frame |

With two Playwright workers the suite is not reliable: concurrent uploads hit a MySQL deadlock (`1213`) on `POST /projects/{id}/assets` (a backend issue outside A4), and paused-seek medians rose to about 210 ms under the shared load. Run e2e with one worker.

### Still open (manual)

- Preview in Firefox and Safari (D12 best effort, including the approximate `<video>` seek fallback where `VideoDecoder` is missing). Playwright's Firefox and WebKit builds are not installed here.
