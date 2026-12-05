# src/test/

## Purpose
Test support for unit and component tests (Vitest + Testing Library + MSW).

## Contents
- `setup.ts`: jest-dom, jsdom stubs (ResizeObserver, matchMedia, pointer capture), MSW lifecycle (`onUnhandledFrame: 'error'`), store reset.
- `builders.ts`: `asset(id, ms, overrides)` (a video with audio, `has_video: true`, `preview_facts: null`) and `audioAsset(id, ms)` (audio-only: `.m4a`, 0×0, shots/captions skipped); the embedded DSL: `project().clip(id, asset(id, s(15)), { src, at }).gap(ms).text(id, text, { at, dur })`, `projectResponse()`.
- `server.ts`: MSW `server`, `fakeBackend(doc, assets, { respond })` (serves the project and upload rules and records committed groups and base versions), `apiError()`, `job()`.
- `render.tsx`: `renderWithProviders()`, and the domain assertion `expectCommitted(backend, [op(...)])`.

## Testing philosophy
Same five rules as the backend: keep scenario data in the test, prefer `it.each` tables, use domain types (`Ms`, `op()`), assert in domain terms (`expectCommitted`), and build scenarios with the DSL.

## Gotchas
- Tests use `VITE_API_BASE=http://localhost/api` (vite.config `test.env`), because Node's fetch needs absolute URLs.
- MSW 3 renamed `onUnhandledRequest` to `onUnhandledFrame`.
