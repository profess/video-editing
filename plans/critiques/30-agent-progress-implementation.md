# Plan 30 implementation review — 2027-01-01

Independent, read-only `code-critic` agent, with fresh context. Reviewed the plan-30 working-tree changes against HEAD, including untracked parsers, clients, progress tracker and tests. Unrelated feature plans were excluded.

## Finding and resolution

**Medium: a tool name arriving after its id did not update the activity.** `ChatParser` can create a tool-call entry before the name arrives. `ProgressTracker` originally checked the activity only when the number of entries grew. The UI could stay on “Thinking…” or an older activity throughout argument generation.

Resolved: reconsider the newest tool's name on every update, while preserving a usable model sentence's precedence. `Progress.NamesAToolWhoseIdArrivesFirst` covers an initially unnamed first tool, a later unnamed second tool, and sentence precedence. The tradeoff is one small activity-table lookup per update. The regression and the existing progress/agent accounting tests pass. The reviewer did not perform a second review of the fix.

## Other findings and limits

No additional material issue found in the shared transport, retry estimates, Claude block preservation, or throttled UI updates. The reviewer ran 31 existing targeted tests successfully. The final validation is recorded in [results](../results/30-agent-progress.md).

The reviewer also noted the missing results document; that document now exists. Live Claude behavior remains unverified without a key. This code review does not replace the two recorded spec goldfish reviews.
