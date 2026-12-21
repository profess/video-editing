# src/agent/

## Purpose
The editing agent: it gives the model the project, the footage log and the tools, and runs the tool calls it answers with (plan 12, D10 step 4). Port of `backend/app/agent/`.

## Contents
- `agent_loop.hpp/.cpp`: `run_agent`. Ends when the model answers without a tool call, or throws `AgentFailed` with what was done `so_far`.
- `llm.hpp/.cpp`: messages, tool calls, and `LlmClient`, the interface to a model.
- `chat_client.hpp/.cpp`: `LlmClient` over an OpenAI-compatible API, with libcurl (D-005).
- `tools.hpp/.cpp`: the tool definitions the model gets: every operation, read tool and perception tool.
- `perception.hpp/.cpp`: the tools that look at footage: transcript, search, silences, fillers, frames.
- `footage_log.hpp/.cpp`: the footage of the main track as text, for the system prompt.
- `system_prompt.hpp/.cpp`: fills in the prompt. CMake embeds its text from `backend/app/agent/prompts/system_v2.md` through `system_prompt_text.hpp.in`.
- `revise_prompt.hpp/.cpp`: the prompt for changing an earlier proposal.
- `json_text.hpp/.cpp`: writes JSON exactly as Python's `json.dumps`.

## How it fits in
Edits only through `src/operations/registry.hpp`. Knows no media files: it reads the index from `src/footage/` and gets frames through `FrameSource`.

## Gotchas
- `run_agent` blocks. Call it off the UI thread, with a copy of the document.
- What the model reads is byte for byte what the web app sends, so the evaluations stay comparable. That is why `json_text` exists; `tests/agent_test.cpp` checks it.
- One deliberate difference: placeholders in the prompt are replaced in one pass. Python replaces them one after another, so a project that contains the text `{footage}` gets the log inserted there too.
- `ChatClient` never puts the token in an error message. Keep it that way.
- The app must not ship a model key (plan 12, D4). `ChatClient` takes any address, so it will talk to the gateway once that exists.
- Accents and letters are compared with macOS's Unicode tables, a possible source of differences on another system.
