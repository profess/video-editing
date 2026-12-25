# plans/

## Purpose
Web/shared plans and the shared plan-tracking convention.

## Contents
- `README.md`: index of plans, status, review evidence and next actions.
- Numbered Markdown files: specs, master plans and execution trackers; each has a Plan tracking block.
- `results/`: experiments, evaluations and implementation evidence.
- `completed/`: historical implemented plans; recorded outstanding checks remain explicit.
- `open-decisions.md`: deferred decisions and revisit triggers.

## How it fits in
Follow the root AGENTS.md workflow and the shared [tracking convention](README.md#tracking-convention). The local README is a navigation view; each plan’s tracking block is authoritative.

## Gotchas
- Keep active plans at stable paths. Review outcomes are metadata, not folders.
- Update the local index with tracking changes. Mark substantive changes as needing a fresh scoped review.
- Never infer review passes, approvals, or validation from implementation alone.
- Preserve legacy evidence; unknown review outcomes are `not-recorded`.
- Add lifecycle directories only when there is a qualifying plan; update links on moves.
