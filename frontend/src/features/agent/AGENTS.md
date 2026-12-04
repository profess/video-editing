# src/features/agent/

## Purpose
Natural-language editing: send a request, watch the job, read the summary, undo the whole agent edit in one click.

## Contents
- `AgentPanel.tsx`: prompt (⌘Enter), example chips, conversation turns (client-side only), `AgentTurn` polling `GET /jobs/{id}` and marking undone edits (`useAgentEditUndone`); sets the store's `agentRunning` (soft lock banner on the timeline).
- `agentErrors.ts`: plain-language messages for failure codes.

## Gotchas
- "Undo agent edit" is offered only while `project.version === result.version` (nothing has changed since the agent's edit).
- A turn shows **Undone** (reply dimmed, operations struck through) when its history group (matched by `agent_job_id` via `useHistory`) has `applied: false`, or was seen and later disappeared (a new edit discarded the redo branch). Redo clears it (BUG-001).
- The panel is force-mounted in the editor's tabs; unmounting it would drop the conversation and stop polling.
