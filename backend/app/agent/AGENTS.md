# app/agent/

## Purpose
The editing agent: an LLM plans tool calls; every call is validated and applied in memory; the caller saves the result as one undo group (plan §6).

## Contents
- `llm.py`: `LLMClient` protocol, `NRPClient` (OpenAI SDK against NRP, temperature 0), `FakeLLMClient` (scripted, for tests), `LLMResponse`, `ToolCall`, `tool_call()` helper.
- `tools.py`: tool definitions generated from the registry with flattened schemas (no `$ref`).
- `prompts/system_v1.md`: the system prompt template (`{project}`, `{assets}`).
- `loop.py`: `run_agent()`: up to N LLM calls within a timeout; tool errors go back to the model; raises `AgentFailed(code)` on `step_limit`, `timeout`, `llm_error`.

## How it fits in
`jobs/handlers.py` runs it inside an agent job and saves via `services/edits.apply_group` with the recorded ids replayed. `scripts/eval_agent.py` runs it directly against the real model.

## Gotchas
- Model output is untrusted: unknown tools, bad JSON, and invalid params become `{ok: false, error}` tool results, never exceptions.
- Every successful edit's tool result includes the full updated project view so the model sees new ids (e.g. after a split).
- Models confuse **timeline time** with **source time** when they use `trim_clip` for range removals (seen with `qwen3-small` on "remove 0:10–0:20 and add a title"). The prompt states the conversion rule explicitly; keep it when editing the prompt, and re-run `scripts/eval_agent.py` after any prompt change.
- The model is configured by `LLM_AGENT_MODEL`; the choice and its evaluation are recorded in `backend/AGENTS.md` and `plans/results/`.
