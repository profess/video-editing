# Open decisions

## Plan tracking

| Field | Value |
|---|---|
| kind | tracker |
| status | implementing |
| goldfish | not-applicable |
| reviewed_revision | not-recorded |
| review_evidence | Not applicable: living navigation/tracking document. |
| blocked_by | none |
| next_action | Resolve a decision when its documented revisit trigger occurs. |

One place for every decision we have deferred. Each row says what we are doing **for now** (the default the code follows), where it came from, and what would make us revisit it. When a decision is made, move it to the "Decided" table with the date and update the source plan and AGENTS.md files.

## Open

| # | Decision | Current default (implemented) | Alternatives | Source | Revisit when |
|---|---|---|---|---|---|
| D2 | Optimistic edits | **None**: drags preview locally, commit on release; server response replaces the document | Port operations to TypeScript for full optimistic updates | 02 §11 | Edit latency becomes noticeable (remote deployment) |
| D3 | Editing while the agent runs | **Soft lock**: warning banner, edits allowed (agent save then fails with a conflict). **Partly resolved by plan 09 (2026-12-05):** Plan-mode jobs no longer lose work to manual edits (nothing is saved; the proposal is shown Out of date and can be re-run or revised) and don't show the banner; Normal jobs still fail with `version_conflict`. | Hard lock the timeline; no warning | 02 §11, [09](completed/09-agent-plan-mode.md) | Users lose Normal-mode agent results by accident |
| D4 | Router | **React Router v7** (library mode) | TanStack Router | 02 §11 | Routes grow beyond a handful |
| D5 | Timeline implementation | **Custom component** | A timeline library | 02 §11 | Multi-track and keyframes make the custom code expensive |
| D6 | Supported viewports | **Desktop only** (≥ 1280 px) | Responsive / tablet | 02 §11 | Demo or user need on smaller screens |
| B1 | User accounts | **None** (single user, no auth) | Accounts + per-user projects | [01 §16](completed/01-sprint-1-backend.md#16-open-questions) | Before any public deployment |
| B2 | Undo history retention | **Keep everything** | Cap to last N groups; prune old snapshots | 01 §16 | History tables grow noticeably |
| B3 | Forward references inside one edit group | **Not supported** (server creates ids; no referring to items created earlier in the same group) | Client-supplied temporary ids | 01 §5.3 | A frontend gesture needs "create then modify" atomically |
| B6 | Proposed backend details P1–P3, P5–P12 | Implemented as proposed | See [01 §14](completed/01-sprint-1-backend.md#14-proposed-choices-to-review) | 01 §14 | Any of them causes friction |
| B7 | Footage index re-analysis | **Manual only** (`POST /assets/{id}/analyze` with `force`); an analyzer `VERSION` bump does not re-run old assets | Automatic re-analysis on version change; index retention limits | [03 §5](completed/03-sprint-3-footage-index.md#5-risks-and-open-points) | An analyzer improves enough that old indexes matter |
| D7 | Transcript UI | **None** (status badges only) | Read-only transcript/shot panel with click-to-seek; transcript-based editing | [03 §2](completed/03-sprint-3-footage-index.md#2-technical-plan) | After sprint 3, or when debugging the index needs it |
| D8 | Overwrite drop | **None** (every drop makes room; plan 04) | Modifier that replaces what is under the dropped clip (trims/removes overlapped clips) | [04 §6](completed/04-make-room-drag.md#6-decisions) | Users need to replace footage in place |

## Decided

| # | Decision | Outcome | Date | Where recorded |
|---|---|---|---|---|
| P4 | Ripple behaviour for text | Simple sync-lock | 2026-11-11 | 01 §3.2 |
| B4 | Sync-lock across tracks | Per-track `sync_lock` (default on); locked tracks never move; a ripple that would overlap clips on another track is rejected (`ripple_blocked`); `remove_ranges` cuts every sync-locked video track | 2026-11-16 | 07 G4, [07-a1 §4.5](completed/07-a1-document-v2.md) |
| B5 | Agent beyond the POC | Normal mode: stateless, all-or-nothing, apply immediately (unchanged). Plan mode: the agent proposes, the user reviews (timeline + preview) and applies exactly what was reviewed; **Revise** is one structured, stateless follow-up. Conversation threads, partial accept (09 O1) and rebasing (09 O5) stay open. | 2026-12-05 | [09](completed/09-agent-plan-mode.md) P9-a, P9-e, P9-l; DECISIONS 030, 034, 041 |
| D1 | Preview source | **Proxies** (≤ 540p H.264, built on upload) once ready; the original until then | 2026-12-01 | [07-a3](completed/07-a3-media-layers.md) A3-f |
| — | Agent model | `qwen3-small` (fallback `minimax-m2`) | 2026-11-11 | backend/AGENTS.md "Model" |
