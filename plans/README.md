# Plans index

Current migration plans stay at stable paths. Status comes from each plan’s tracking block; legacy review claims do not establish current readiness.

| Plan | Status | Goldfish | Blocker / next action |
|---|---|---|---|
| [10-editing-toolkit](10-editing-toolkit.md) | implementing | needs-retest | All four stages are built ([M1](results/10-m1.md), [M2](results/10-m2.md), [M3](results/10-m3.md), [M4](results/10-m4.md), [beats](results/10-beats.md)). Left: the user makes an edit of their own footage to a song. |
| [13-desktop-app](13-desktop-app.md) | implementing | needs-retest | All stages are built. Run the demo with the real models, then settle the open points of stage 1. |
| [15-long-videos](15-long-videos.md) | implementing | needs-retest | All steps are built ([results](results/15-long-videos-2026-12-26.md)). The user confirms the proposals in section 5. The failing agent cases G4 and G5 are ideas I-4 and I-5. |
| [20-faster-montages](20-faster-montages.md) | implementing | not-run | Step a is built. Rework steps c and d as section 6 says (faster, and the drop by beat strength), then a goldfish review. |
| [25-sound](25-sound.md) | ready | passed | Stage E. Build step 1 ([round 3](critiques/25-sound-goldfish-round-3.md) and its follow-up check passed). |
| [26-export-options](26-export-options.md) | draft | changes-needed | Stage F. Plan 23, which step 4 needs, is built. Work in [round 2](critiques/26-export-options-goldfish-round-2.md); the user confirms §6. |
| [27-transitions-and-time](27-transitions-and-time.md) | ready | passed | Stage G, two parts, both passed ([round 4](critiques/27-transitions-and-time-goldfish-round-4.md)). Build step 1a. |
| [28-masks-and-tracking](28-masks-and-tracking.md) | draft | changes-needed | Stage H. Parts 1–3 passed. [Round 4](critiques/28-masks-and-tracking-goldfish-round-4.md): part 4 still needs its cut-boundary and no-op/undo findings settled before it is built; no further review for now. |
| [29-files-from-originals](29-files-from-originals.md) | draft | changes-needed | Stage I. [Round 2](critiques/29-files-from-originals-goldfish-round-2.md): the waiting export is decided; commit validation, recovery controls and copied settings must be settled before they are built; no further review for now. |
| [31-cut-out-persons](31-cut-out-persons.md) | ready | passed | The former part 5 of plan 28. [Round 2](critiques/31-cut-out-persons-goldfish-round-2.md) passed. Step 0, a trial on real footage, can start; the rest needs steps 1 and 5 of plan 29 and part 1 of plan 28. |
| [30-agent-progress](30-agent-progress.md) | implementing | passed | Live token count and what the agent is working on. All steps are built ([results](results/30-agent-progress.md)). Left: try it with a Claude key. |
| [12-desktop-migration](completed/12-desktop-migration.md) | completed | needs-retest | None. The real-model evaluation and the gateway question continue in plan 13. |
| [14-agent-perception](completed/14-agent-perception.md) | completed | passed | None. Steps A to D are built; step E (retake tool) and the written-up evaluation were left out. |
| [15-simplify-code](completed/15-simplify-code.md) | completed | not-run | None. [Results](results/15-simplify-code.md); the checks by hand were not done. |
| [16-subfolders](completed/16-subfolders.md) | completed | needs-retest | None. [Results](results/16-subfolders.md). |
| [17-github-actions](completed/17-github-actions.md) | completed | not-run | None. [Results](results/17-github-actions.md). |
| [18-desktop-only](completed/18-desktop-only.md) | completed | needs-retest | None. [Results](results/18-desktop-only.md). |
| [editing-catalog](editing-catalog.md) | draft | not-applicable | Every kind of edit that production editors have, and the foundations they need. Its [stages](editing-catalog.md#stages) are plans 21 to 29. |
| [24-pictures-and-shapes](completed/24-pictures-and-shapes.md) | completed | passed | None. [Results](results/24-pictures-and-shapes.md). |
| [23-rich-text-and-captions](completed/23-rich-text-and-captions.md) | completed | needs-retest | None. [Results](results/23-rich-text-and-captions.md). |
| [22-quick-edits](completed/22-quick-edits.md) | completed | needs-retest | None. [Results](results/22-quick-edits.md). |
| [21-effect-list](completed/21-effect-list.md) | completed | needs-retest | None. [Results](results/21-effect-list.md). |
| [19-agent-tab-default](completed/19-agent-tab-default.md) | completed | not-run | None. [Results](results/19-agent-tab-default.md). |
| [capability-roadmap](capability-roadmap.md) | draft | not-applicable | Select the next capability and link its numbered specification. |

Nine review rounds of plan 10 were about its version for the web app, plan 12 records a 2026-12-19 round, and plan 13 records two 2026-12-20 rounds. Their reviewed revisions are not recorded, so these are historical evidence, not current passes. No new goldfish review was performed during this organization. Plan 10's version for the Mac app had three rounds on 2026-12-27.

## Idea inbox

[ideas.md](ideas.md) captures rough proposals before they become numbered specs. Entries include editing-agent follow-up questions to a vision specialist, targeted transcript retrieval, modularizing the C++ app to limit technical debt, and showing what the agent is doing while it works.

## Supporting records

- [Perception critique](critiques/agent-perception.md)
- [Goldfish review of plan 14, round 1](critiques/14-agent-perception-goldfish-round-1.md)
- [Goldfish review of plan 14, round 2](critiques/14-agent-perception-goldfish-round-2.md)
- [Goldfish review of plan 14, round 3](critiques/14-agent-perception-goldfish-round-3.md)
- [Goldfish review of plan 15 (long videos), round 1](critiques/15-long-videos-goldfish-round-1.md)
- [Goldfish review of plan 16, round 1](critiques/16-subfolders-goldfish-round-1.md)
- [Goldfish review of plan 18, round 1](critiques/18-desktop-only-goldfish-round-1.md)
- Goldfish reviews of plans 21 to 26, round 1: [21](critiques/21-effect-list-goldfish-round-1.md), [22](critiques/22-quick-edits-goldfish-round-1.md) ([round 2](critiques/22-quick-edits-goldfish-round-2.md)), [23](critiques/23-rich-text-and-captions-goldfish-round-1.md) ([round 2](critiques/23-rich-text-and-captions-goldfish-round-2.md)), [24](critiques/24-pictures-and-shapes-goldfish-round-1.md) ([round 2](critiques/24-pictures-and-shapes-goldfish-round-2.md), [round 3](critiques/24-pictures-and-shapes-goldfish-round-3.md), [round 4](critiques/24-pictures-and-shapes-goldfish-round-4.md)), [25](critiques/25-sound-goldfish-round-1.md) ([round 2](critiques/25-sound-goldfish-round-2.md), [round 3](critiques/25-sound-goldfish-round-3.md)), [26](critiques/26-export-options-goldfish-round-1.md)
- Goldfish reviews of plan 30: [round 1](critiques/30-agent-progress-goldfish-round-1.md), [round 2](critiques/30-agent-progress-goldfish-round-2.md)
- [Long-video critique](critiques/long-videos.md)
- [Code-size critique](critiques/code-size.md)
- [Operation port results](results/12-step3-operations-2026-12-20.md)
- [Playback measurements, plan 13 stage 1](results/13-stage1-playback-2026-12-22.md)
- [Export quality, plan 13 stage 5](results/13-stage5-export.md)
- [Long-video baseline, plan 15](results/15-long-video-baseline-2026-12-22.md)
- [Long-video results, plan 15](results/15-long-videos-2026-12-26.md)
- [Measurements for plan 30](results/30-agent-progress-measurements-2027-01-01.md)
- [Why a call has 15,000 tokens, and what the tools cost](results/30-tool-definitions.md)
- [Agent/analyzer port results](results/12-step4-5-agent-analyzers-2026-12-20.md)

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
