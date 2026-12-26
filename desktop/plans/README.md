# Desktop plans index

Current migration plans stay at stable paths. Status comes from each plan’s tracking block; legacy review claims do not establish current readiness.

| Plan | Status | Goldfish | Blocker / next action |
|---|---|---|---|
| [10-editing-toolkit](10-editing-toolkit.md) | draft | needs-retest | Confirm O9–O31, then establish the current reviewed revision. |
| [13-desktop-app](13-desktop-app.md) | implementing | needs-retest | All stages are built. Run the demo with the real models, then settle the open points of stage 1. |
| [15-long-videos](15-long-videos.md) | implementing | needs-retest | All steps are built ([results](results/15-long-videos-2026-12-26.md)). The user confirms the proposals in section 5. The failing agent cases G4 and G5 are ideas I-4 and I-5. |
| [12-desktop-migration](completed/12-desktop-migration.md) | completed | needs-retest | None. The real-model evaluation and the gateway question continue in plan 13. |
| [14-agent-perception](completed/14-agent-perception.md) | completed | passed | None. Steps A to D are built; step E (retake tool) and the written-up evaluation were left out. |
| [15-simplify-code](completed/15-simplify-code.md) | completed | not-run | None. [Results](results/15-simplify-code.md); the checks by hand were not done. |
| [16-subfolders](completed/16-subfolders.md) | completed | needs-retest | None. [Results](results/16-subfolders.md). |
| [17-github-actions](completed/17-github-actions.md) | completed | not-run | None. [Results](results/17-github-actions.md). |
| [18-desktop-only](18-desktop-only.md) | draft | needs-retest | [Round 1](critiques/18-desktop-only-goldfish-round-1.md): pass with changes, all worked in. The user decides: a short round 2, or start. |
| [capability-roadmap](capability-roadmap.md) | draft | not-applicable | Select the next capability and link its numbered specification. |

Plan 10 records nine historical review rounds, plan 12 records a 2026-12-19 round, and plan 13 records two 2026-12-20 rounds. Their reviewed revisions are not recorded, so these are historical evidence, not current passes. No new goldfish review was performed during this organization.

## Idea inbox

[ideas.md](ideas.md) captures rough proposals before they become numbered specs. Entries include editing-agent follow-up questions to a vision specialist, targeted transcript retrieval, and modularizing the C++ app to limit technical debt.

## Supporting records

- [Perception critique](critiques/agent-perception.md)
- [Goldfish review of plan 14, round 1](critiques/14-agent-perception-goldfish-round-1.md)
- [Goldfish review of plan 14, round 2](critiques/14-agent-perception-goldfish-round-2.md)
- [Goldfish review of plan 14, round 3](critiques/14-agent-perception-goldfish-round-3.md)
- [Goldfish review of plan 15 (long videos), round 1](critiques/15-long-videos-goldfish-round-1.md)
- [Goldfish review of plan 16, round 1](critiques/16-subfolders-goldfish-round-1.md)
- [Long-video critique](critiques/long-videos.md)
- [Code-size critique](critiques/code-size.md)
- [Operation port results](results/12-step3-operations-2026-12-20.md)
- [Playback measurements, plan 13 stage 1](results/13-stage1-playback-2026-12-22.md)
- [Export quality, plan 13 stage 5](results/13-stage5-export.md)
- [Long-video baseline, plan 15](results/15-long-video-baseline-2026-12-22.md)
- [Long-video results, plan 15](results/15-long-videos-2026-12-26.md)
- [Agent/analyzer port results](results/12-step4-5-agent-analyzers-2026-12-20.md)

See the [shared tracking convention](../../plans/README.md#tracking-convention) and [web/shared plans index](../../plans/README.md). `completed/` holds finished plans. Create `retired/` only when a desktop plan qualifies; neither is a review-status folder.
