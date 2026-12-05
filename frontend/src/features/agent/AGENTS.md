# src/features/agent/

## Purpose
Natural-language editing: send a request in **Normal** mode (applied right away, undo in one click) or **Plan** mode (the agent proposes; the user reviews, then applies, revises, or discards; plan 09), watch the job, read the summary.

## Contents
- `AgentPanel.tsx`: request box (⌘Enter sends; **Shift+Tab** cycles Normal → Plan only while the box has focus), Normal | Plan `ToggleGroup` + `aria-live` announcement, Send / Propose button, example chips (fill only), conversation turns (client-side only), single-flight `submit` (checks `agentJobActive`), Discard's ownership rule. Normal submits are disabled in Proposed view.
- `AgentTurn.tsx`: one turn (`Turn`: prompt, mode, `revise`, `sourceReviewJobId`, job id): polls `GET /jobs/{id}`, writes `agentJobActive` (any job) and `agentRunning` (Normal jobs only, the timeline banner); opens its review on success if it still owns it; shows the drafting message, the reply, Applied / Out of date status, Review, Re-run, Retry (keeps the submitted mode and revision), Undo, Undone (`useAgentEditUndone`). Renders `ReviewCard` when it is the open review.
- `ReviewCard.tsx`: the open review: reply, Out of date, Current | Proposed toggle (the only control that switches `reviewView`), changes list (`diffDocuments`), operations, Apply (`useApplyProposal`), Revise (inline feedback field, ⌘Enter), Re-run (when Out of date or unapplyable), Discard. Detects Out of date (forces Current, refetches the job once for a lost Apply response), a cache behind the proposal (refetch), and an Apply made elsewhere (closes).
- `OperationList.tsx`: operations in plain language (`describeOperation`), struck through once undone.
- `agentMode.ts`: `UiMode`, `MODES` cycle, `nextMode`, `localStorage` persistence (`agentMode`; anything but `plan` = Normal), `requestMode` (`normal`→`apply`, `plan`→`propose`).
- `agentErrors.ts`: plain-language messages for job and request failure codes (incl. `proposal_too_large`, `proposal_unsupported`, `proposal_replay_failed`, `revise_not_allowed`), `agentRequestErrorMessage`.

## How it fits in
Reads results only through `agentResultOf` / `reviewableProposal` (`@/features/editor/model`); review state (`openReviewJobId`, `reviewOwnerJobId`, `reviewView`, `applyingJobId`, `agentJobActive`) is in the editor store; the proposal itself is the cached job.

## Gotchas
- Undo offer: `applied` results while `project.version === result.version`; proposals only once `applied_version` is set and equals `project.version` (an unapplied proposal's base equals the current version, so the old rule would undo an unrelated edit).
- Ownership (plan 09 §4.3): the latest Plan submit (typed, Revise, Re-run, Retry) or a Review click owns the single review; it opens on success only while still the owner. Discard drops ownership only if the owner is the open review or was launched from it (`sourceReviewJobId`). Opening never switches to Proposed; replacing keeps the view (unless Out of date).
- One job at a time: every turn writes the shared `agentJobActive`, correct only because jobs are single-flight; "a Revise/Re-run from the open review is running" is derived from the last turn.
- While an Apply is in flight (`applyingJobId`), every review action and Review button is disabled.
- A turn shows **Undone** when its history group (matched by `agent_job_id`, which Apply also writes) has `applied: false`, or was seen and later disappeared. Redo clears it (BUG-001).
- The panel is force-mounted in the editor's tabs; unmounting it would drop the conversation, the open review, and polling.

Proposal review lists track changes and labels all items with their track name and kind.
