# app/agent/

## Purpose
The editing agent: an LLM plans tool calls; edits are validated and applied in memory; perception tools let it read the footage index and look at frames; the caller saves the result as one undo group (plan 01 §6, plan 03 §4.6-4.7).

## Contents
- `llm.py`: `LLMClient` protocol (`complete(messages, tools=())`; without tools the request carries no tool fields), `NRPClient` (OpenAI SDK against NRP, temperature 0), `FakeLLMClient` (scripted; optional `fallback` answers every request after the script; records `requests` and the offered `tools_requests`), `LLMResponse`, `ToolCall`, `tool_call()` helper.
- `tools.py`: `tool_definitions(*, vision)`: every registered operation and read tool plus the perception tools, with flattened schemas (no `$ref`); without `vision`, perception tools with `needs_vision` (`view_frames`) are left out.
- `perception.py`: `PerceptionContext` (indexes, `FrameSource`, `view_calls_left`), `PerceptionResult` (JSON data + labeled JPEGs), and the tools `get_transcript`, `find_in_transcript`, `get_silences`, `find_fillers`, `view_frames` (`PERCEPTION_TOOLS`, `run_perception_tool`; `PerceptionSpec.needs_vision` marks `view_frames`). `FILLER_WORDS` + `is_filler` (repeated letters collapsed, so "Ummm" counts; hyphenated forms don't). Results meant to be cut are capped at `MAX_CUT_RANGES` (= `remove_ranges` limit). Errors are `OperationError`s, like operations.
- `footage_log.py`: pure `format_footage_log()`: SHOT / SAID / SILENCE lines in timeline order with exact ms, within a 12 000-char budget (drops speech first, then truncates with a note pointing to `get_transcript` and `get_silences`, never `view_frames`), plus "Still indexing" lines.
- `prompts/system_v2.md`: the system prompt (`{seeing}`, `{project}`, `{assets}`, `{footage}`); silence and filler rules (plan 06). `system_v1.md` is kept for history.
- `loop.py`: `run_agent(..., perception=...)`: up to N LLM calls within a timeout; operations, read tools, and perception tools dispatched by name; tool errors go back to the model; `view_frames` images follow the tool messages as one user message per turn; only the 2 newest image messages are kept; `AgentResult.looked_at`; `{seeing}` is `SEEING_WITH_FRAMES` or `SEEING_WITHOUT_FRAMES` depending on `perception.frames`, and a `needs_vision` tool called without frames is an `unknown_tool`; raises `AgentFailed(code)` on `step_limit`, `timeout`, `llm_error`.

## How it fits in
`jobs/handlers.py` runs it inside an agent job (with an `FfmpegFrameSource` only when `LLM_AGENT_VISION=true`, and indexes from `services/analysis.load_indexes`) and saves via `services/edits.apply_group` with the recorded ids replayed. `scripts/eval_agent.py` and `scripts/eval_footage.py` run it directly against the real model.

## Gotchas
- Model output is untrusted: unknown tools, bad JSON, and invalid params become `{ok: false, error}` tool results, never exceptions.
- Every successful edit's tool result includes the full updated project view so the model sees new ids (e.g. after a split).
- **The agent never sees source time for footage.** Perception tools recompute `map_to_timeline` from the *current* working document on every call, so their times stay right after edits; the footage log in the prompt is a snapshot of the starting document (the prompt says so).
- OpenAI-style tool messages can't carry images, so frames go in a user message right after the tool messages. Gemma 4 accepts this order (checked 2026-11-12).
- Models confuse **timeline time** with **source time** when they use `trim_clip` for range removals (seen with `qwen3-small`). The prompt states the conversion rule and steers range removals to `remove_ranges`; keep both when editing the prompt, and re-run both evals after any prompt, tool, or model change.
- The model is configured by `LLM_AGENT_MODEL`; the choice and its evaluation are recorded in `backend/AGENTS.md` and `plans/results/`. **Never offer image tools to a text-only model:** `view_frames` exists only when `LLM_AGENT_VISION=true` (the frame source is the switch). With vision off, "view_frames" appears nowhere in the prompt, the footage log, or the tools.
- Silences are cut from SILENCE ranges, never from gaps between SAID lines (Whisper's word timings around pauses are imprecise); fillers come from `find_fillers`, and naming some fillers means all of them (plan 06).
