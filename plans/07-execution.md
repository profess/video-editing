# 07-execution: how plan 07 gets built

## Plan tracking

| Field | Value |
|---|---|
| kind | tracker |
| status | implementing |
| goldfish | not-applicable |
| reviewed_revision | not-recorded |
| review_evidence | Not applicable: living navigation/tracking document. |
| blocked_by | See outstanding checks in the phase tracker. |
| next_action | Reconcile phase A follow-up checks with the tracker and results. |

Status: **active**, created 2026-11-13. The *what* is in [07-foundations.md](07-foundations.md); this file is the *how and in what order*. Update the tracker at the bottom as steps finish. Feature list served: [capability-roadmap.md](../desktop/plans/capability-roadmap.md).

## 1. Goal

Ship the 07 foundations fast **without** giving up the project's rules: every step is spec'd, goldfish-tested, test-first where rules are shared across languages, reviewed, and leaves the elephant (specs + AGENTS.md) current.

## 2. Step 1: close the schema gaps (before any phase A spec)

The roadmap's † items (things v2 has no place for) are decided in [07 §3.1 and §10](07-foundations.md#31-room-to-grow), each as **in v2**, **later, additive** or **out of v2**.

**Additive-growth rule (07 G17):** a new document field whose default means "today's behavior" needs no migration and no `schema_version` bump, because Pydantic fills the default when an old document loads. So v2 does **not** reserve fields early (root rule: no dead scaffolding). Only reshapes (renames, changed types, changed meaning, new union members without a discriminator) are decided before A1.

## 3. Step 2: phase A is split into five steps

Each step gets its own spec `07-a<N>-<slug>.md`, a goldfish test in a fresh session, then implementation in a fresh session.

| Step | Scope | Depends on | Done when |
|---|---|---|---|
| **A1** | Document v2 models, `upgrade_v1_to_v2`, Alembic data migration; track operations with `sync_lock`; existing operations made track-aware (main track keeps today's behavior when `track_id` is omitted); regenerated TS types; frontend compiles against v2 with the **same UI** (one video + one text track shown) | – | All existing backend/frontend tests and agent evals pass on v2; migration table tests pass |
| **A2** | Thinnest end-to-end slice: `compositor/` package (`sceneAt` plain layers + text, `audioPlan`, canonical case tables), npm workspaces root, `renderer/` service (Playwright Chromium, WebCodecs, `OfflineAudioContext`, FFmpeg mux, streaming), export job calls it **behind a setting**; `/capabilities` skeleton + contract test | A1 | **Parity check:** renderer output matches the old FFmpeg compiler on the existing single-track render test cases (frame colors at times, durations, audio levels), plus 2-video-track and audio-track cases |
| **A3** | `proxy` and `intermediate` media layers (FFmpeg on upload, phase 0 settings); backfill for existing assets; **re-measure** render speed, size and memory with real footage (07 §11) | A1 (can run in parallel with A2) | Layers built and served through storage; measurements in `plans/results/` |
| **A4.0** | Frame-exact preview proxies (proxy v2 aligned with the intermediate), `AssetOut.preview_facts`, startup rebuild of outdated layers ([07-a4-0](completed/07-a4-0-preview-proxy-v2.md)) | A2, A3 | P1-P4 in the spec: proxy and intermediate share rate and frame count; preview facts equal export facts |
| **A4** | Editor preview on the compositor: one canvas drawn by `sceneAt`/`draw` with text; `<video>` proxy pool during playback, WebCodecs when paused/scrubbing, WebAudio mix from `audioPlan` ([07-a4](completed/07-a4-compositor-preview.md)) | A4.0 | V1–V10 in the spec: exact paused frames on a frame-numbered clip, layers match the export, plan 05 scrubbing, playback and latency budgets |
| **A5** | N-track timeline UI (headers: mute, hide, lock, sync-lock; add-track menu; drag between tracks); agent tools + eval cases ("b-roll over 0:05-0:10", "music under everything"); switch exports to the renderer and **delete `render/compiler.py`**; fix root AGENTS.md rules 1 and 4 | A2, A4 | New evals pass; old compiler gone; AGENTS.md hierarchy updated |

**Order change (user, 2026-12-01):** **A3 is built before A2**, because the renderer reads intermediates (originals are never decoded in a browser), so A2 would otherwise need a throwaway stopgap. A2 also **adds audio tracks to the document** (an `audio` track kind with audio clips, HTTP only; the agent gets them in A5). Build order: A3 → A2 → **plan 08 (accepted upload formats: shown in the drop zone, picker filter, pre-upload checks, specific rejection reasons; own spec, user 2026-12-01)** → A4 → A5.

Phases B–E get the same treatment when they start: small specs, one property/effect/transition per session where possible.

## 4. How we go fast

- **Fixed contracts first, then parallel sessions.** After A1 merges, the generated TS types, `capabilities.json`, and the renderer HTTP contract (07 §5) are the boundaries. A2 and A3 run in parallel sessions in separate git worktrees.
- **Thin slice before breadth.** A2 proves the whole path with plain layers before any UI or property work.
- **Registry-shaped work after A.** In B and D, each property, effect or transition is a registry entry + one draw module + case-table rows + an eval case: small, independent sessions.

## 5. Practices every step follows

1. **Spec → goldfish test → implement**, each in a fresh session (root AGENTS.md workflow).
2. **Tests first for shared rules:** canonical case tables (`sceneAt`, durations with speed, make-room, sync-lock ripple) and the contract test are written before the code they check.
3. **Strangler, not big bang:** the FFmpeg compiler keeps working until the renderer passes the parity check; then it is deleted in the same change that switches over.
4. **Eval-gated:** a phase is not done until its agent eval cases pass; existing evals never regress.
5. **Independent review** (`code-critic` / `mean-review`) of each step before merge.
6. **Feed the elephant in the same change:** AGENTS.md + CLAUDE.md shims for new directories (`compositor/`, `renderer/`), spec updated if implementation diverged, results in `plans/results/`, roadmap marks updated.

## 6. Tracker

| Step | Spec | Goldfish | Implemented | Notes |
|---|---|---|---|---|
| 1. Schema gaps | 07 §3.1, §10 | – | – | done 2026-11-13 (G17–G20 user; G21–G25 rec.) |
| A1 | [07-a1-document-v2.md](completed/07-a1-document-v2.md) | skipped (user: implement directly) | **done 2026-11-16** | [results](results/07-a1-document-v2-2026-11-16.md): all §5 checks pass; agent eval 50/50 |
| A2 | [07-a2-compositor-renderer.md](completed/07-a2-compositor-renderer.md) | 2026-12-01: NOT READY → 21 gaps fixed, decisions confirmed | **done 2026-12-04** | built after A3; [results](results/07-a2-compositor-renderer-2026-12-04.md): parity 5/5, 439 backend + 159 frontend tests, compositor export of a real project via the API; 4K output OOM open |
| A3 | [07-a3-media-layers.md](completed/07-a3-media-layers.md) | 2026-12-01: NOT READY → fixed, decisions confirmed | **done 2026-12-01** | 396 backend + 156 frontend tests; live backfill and HEVC proxy checked; measurements in results |
| A4.0 | [07-a4-0-preview-proxy-v2.md](completed/07-a4-0-preview-proxy-v2.md) | 2026-12-04: READY after mechanical fixes | **implemented 2026-12-04** (P3 open) | [results](results/07-a4-0-preview-proxy-v2-2026-12-04.md): 461 backend (5 renderer-parity skipped) + 159 frontend + 39 compositor tests green; v2 proxy builds as fast as v1; restart on the dev database (P3) still to do |
| A4 | [07-a4-compositor-preview.md](completed/07-a4-compositor-preview.md) | readiness test of A4's scope 2026-12-04: NOT READY → this spec; goldfish review done | **implemented 2026-12-05** (manual Firefox/Safari check open) | [results](results/07-a4-compositor-preview-2026-12-04.md): V1-V10 automated and green on Chromium; 538 backend (parity 5/5) + 258 frontend + 41 compositor + 22 renderer tests; e2e 18 passed (2 repeats, 1 worker); V5 medians 74/142/81 ms, V4 99.2 % / 1 frame; same-facts proxy rebuild is a known limitation (DECISIONS 042) |
| A5 | [07-a5-multitrack-editor.md](completed/07-a5-multitrack-editor.md) | 4 rounds | **implemented 2026-12-05** (live eval pending) | [results](results/07-a5-2026-12-05.md) |
