# src/model/

## Purpose
Talks to a language model. Knows nothing about editing.

## Contents
- `llm.hpp/.cpp`: messages, tool calls, and `LlmClient`, the interface to a model.
- `chat_client.hpp/.cpp`: `LlmClient` over an OpenAI-compatible API, with libcurl (D-005).
- `stop.hpp`: `StopFlag`, which ends a run, a request or an analysis from another thread.

## How it fits in
The agent and the caption analyzer use it. Depends only on `src/document/`, for JSON values.

## Gotchas
- To stop an agent run, give the same `StopFlag` to `AgentOptions` and to `ChatClient`: the first ends it between steps, the second during a request.
- An answer may take until the deadline and is never asked for again because it is slow. So give every request a deadline that fits: captions have 90 s each.
- `ChatClient` never puts the token in an error message. Keep it that way.
