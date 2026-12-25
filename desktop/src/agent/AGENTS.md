# src/agent/

## Purpose
The editing agent: it gives the model the project, the footage log and the tools, and runs the tool calls it answers with (plan 12, D10 step 4). It began as a port of `backend/app/agent/` and has gone further since plan 14.

## Contents
- `agent_loop.hpp/.cpp`: `run_agent`. Ends when the model answers without a tool call, or throws `AgentFailed` with what was done `so_far`. If the edit left likely mistakes, the model gets one review round first; its result counts only if it isn't worse (plan 14 §4.3).
- `llm.hpp/.cpp`: messages, tool calls, and `LlmClient`, the interface to a model.
- `chat_client.hpp/.cpp`: `LlmClient` over an OpenAI-compatible API, with libcurl (D-005).
- `stop.hpp`: `StopFlag`, which ends a run, a request or an analysis from another thread.
- `json_text.hpp/.cpp`: writes JSON exactly as Python's `json.dumps`.
- **`prompts/`**: text the model reads.
  - `system_prompt.hpp/.cpp`: fills in the prompt. CMake embeds its text from `system_v3.md` through `system_prompt_text.hpp.in`.
  - `footage_log.hpp/.cpp`: the footage of the main track as text, for the system prompt.
  - `library_summary.hpp/.cpp`: one line about each file, for the system prompt.
  - `revise_prompt.hpp/.cpp`: the prompt for changing an earlier proposal.
- **`tools/`**: what the model can call.
  - `tools.hpp/.cpp`: the tool definitions the model gets: every operation, read tool and perception tool.
  - `perception.hpp/.cpp`: the tools that look at footage: transcript, silences, fillers, frames, and `search_footage` and `get_asset_footage` for files that are not on the timeline.

## How it fits in
Edits only through `src/operations/registry.hpp`. Knows no media files: it reads the index from `src/footage/` and gets frames through `FrameSource`.

## Gotchas
- To stop a run, give the same `StopFlag` to `AgentOptions` and to `ChatClient`: the first ends it between steps, the second during a request.
- `run_agent` blocks. Call it off the UI thread, with a copy of the document.
- The prompt and tools are no longer the web app's. The web app's own tools and their answers must still match it, down to the JSON text (`json_text`); `tests/agent_test.cpp` checks that.
- Times are timeline ms everywhere except in `search_footage`, `get_asset_footage` and the library summary, whose fields are called `source_…`.
- Projects with more than 30 clips and texts are not repeated after each edit: the answer has `changes` instead of `project`.
- No code or prompt may depend on which model is used.
- One deliberate difference: placeholders in the prompt are replaced in one pass. Python replaces them one after another, so a project that contains the text `{footage}` gets the log inserted there too.
- `ChatClient` never puts the token in an error message. Keep it that way.
- The app must not ship a model key (plan 12, D4). The key comes from the user's Settings (`src/app/settings/model_settings`).
- Accents and letters are compared with macOS's Unicode tables, a possible source of differences on another system.
