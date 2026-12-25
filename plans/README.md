# Plans index

Tracking introduced 2026-12-22. Review claims are limited to evidence retained in the repository.

## Current web / shared plans

| Plan | Status | Goldfish | Blocker / next action |
|---|---|---|---|
| [07-foundations](07-foundations.md) | implementing | not-recorded | Scope the next detailed phase after completed phase A. |
| [07-execution](07-execution.md) | implementing | not-applicable | Reconcile phase A follow-up checks with the tracker and results. |
| [open-decisions](open-decisions.md) | implementing | not-applicable | Resolve a decision when its documented revisit trigger occurs. |

## Idea inbox

Capture new product ideas in the [idea inbox](../desktop/plans/ideas.md). Entries are proposals; link a numbered spec when an idea is designed.

## Desktop plans

See the [desktop index](../desktop/plans/README.md) for migration, app stages, perception and the capability roadmap.

## Completed plans

Legacy completion placement is preserved; outstanding checks remain visible below and in each plan.

| Plan | Status | Goldfish | Next action |
|---|---|---|---|
| [01-sprint-1-backend](completed/01-sprint-1-backend.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [02-sprint-2-frontend](completed/02-sprint-2-frontend.md) | completed (legacy) | not-run (recorded skip) | none; retain any accepted limitations documented below. |
| [03-sprint-3-footage-index](completed/03-sprint-3-footage-index.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [04-make-room-drag](completed/04-make-room-drag.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [05-playhead-scrubbing](completed/05-playhead-scrubbing.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [06-agent-footage-fixes](completed/06-agent-footage-fixes.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [07-0-headless-export-spike](completed/07-0-headless-export-spike.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [07-a1-document-v2](completed/07-a1-document-v2.md) | completed (legacy) | not-run (recorded skip) | none; retain any accepted limitations documented below. |
| [07-a2-compositor-renderer](completed/07-a2-compositor-renderer.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [07-a3-media-layers](completed/07-a3-media-layers.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [07-a4-0-preview-proxy-v2](completed/07-a4-0-preview-proxy-v2.md) | completed (legacy) | not-recorded (see legacy evidence) | Record P3 dev-database restart/backfill checks still open in the legacy status. |
| [07-a4-compositor-preview](completed/07-a4-compositor-preview.md) | completed (legacy) | not-recorded (see legacy evidence) | Record the Firefox/Safari manual check still open in the legacy status. |
| [07-a5-multitrack-editor](completed/07-a5-multitrack-editor.md) | completed (legacy) | not-recorded (see legacy evidence) | Reconcile the live-evaluation follow-up in the [phase tracker](07-execution.md#6-tracker). |
| [08-accepted-formats](completed/08-accepted-formats.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [09-agent-plan-mode](completed/09-agent-plan-mode.md) | completed (legacy) | not-recorded (see legacy evidence) | Record the live evals and gated agent E2E check still open in the legacy status. |
| [11-demo-readiness](completed/11-demo-readiness.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |
| [bugs](completed/bugs.md) | completed (legacy) | not-recorded (see legacy evidence) | none; retain any accepted limitations documented below. |

## Tracking convention

Folders describe lifecycle or document purpose, not review outcomes:

- Current plans, drafts, master plans and trackers stay here with stable paths.
- `completed/` holds fully implemented plans with required validation/results recorded.
- `critiques/` holds review reports, including goldfish reports.
- `results/` holds experiments, evaluations, measurements and implementation evidence.
- `retired/` holds abandoned or superseded plans; name the reason and replacement. Create it when the first plan is retired; do not create empty scaffolding.

Every current or completed plan has a **Plan tracking** block. Living roadmaps and decision trackers use `kind` to distinguish them from implementation specs. Its fields are authoritative for tracking; older narrative status paragraphs preserve historical context.

| Field | Allowed values / meaning |
|---|---|
| `kind` | `spec`, `master`, `roadmap`, or `tracker` |
| `status` | `draft`, `ready`, `implementing`, `completed`, `retired` |
| `goldfish` | `not-run`, `changes-needed`, `passed`, `needs-retest`, `not-recorded`; `not-applicable` only for roadmaps/trackers |
| `reviewed_revision` | Commit SHA or explicit spec revision covered by the review; `not-recorded` for legacy evidence |
| `review_evidence` | Relative Markdown link to report(s), or an explicit note about legacy narrative evidence |
| `blocked_by` | Concrete dependencies or undecided choices; `none` if known clear |
| `next_action` | One concrete action, or `none` when finished |

`ready` requires agreed decisions, implementable detail, and a current passing goldfish review (or an explicitly recorded user waiver). A reviewer passing a spec does not approve its undecided design choices. Mark an affected review `needs-retest` after substantive scope, behavior or interface changes; typo corrections do not invalidate it. Save future goldfish reports in `critiques/NN-slug-goldfish-round-N.md` with reviewed revision, scope/stage, comprehension, critique, readiness, findings and resolution links. Never infer a pass from implementation, a review mention, or missing evidence. `not-recorded` means unknown, not that a review never happened.

Large plans have a stage table with status, goldfish evidence and next action per stage. A review of one stage does not approve later stages. Keep overall status active until all required stages finish. Update the local README index whenever tracking changes; metadata in the plan is the source of truth.

Legacy files already in `completed/` retain their paths. Any recorded unfinished checks remain explicit in their next action; their placement is historical, not a new assertion that those checks passed. Do not move additional plans there with required checks unfinished.
