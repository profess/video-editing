# src/features/agent/

## Purpose
Natural-language editing: send a request, watch the job, read the summary, undo the whole agent edit in one click.

## Contents
- `AgentPanel.tsx`: prompt (⌘Enter), example chips, conversation turns (client-side only), `AgentTurn` polling `GET /jobs/{id}`; sets the store's `agentRunning` (soft lock banner on the timeline).
- `agentErrors.ts`: plain-language messages for failure codes.

## Gotchas
- "Undo agent edit" is offered only while `project.version === result.version` (nothing has changed since the agent's edit).
- The panel is force-mounted in the editor's tabs; unmounting it would drop the conversation and stop polling.
