# src/model/

## Purpose
Talks to a language model. Knows nothing about editing.

## Contents
- `llm.hpp/.cpp`: messages, tool calls, and `LlmClient`, the interface to a model.
- `streaming_client.hpp/.cpp`: what both clients share: the HTTP request with libcurl (D-005), stopping, asking again, and leaving out what a server refuses.
- `stream_parser.hpp/.cpp`: the lines of a streamed answer, whatever pieces they arrive in.
- `chat_client.hpp/.cpp`: OpenAI-compatible servers: the request and its chunks.
- `claude_client.hpp/.cpp`: Anthropic's own API: translates the messages, and its chunks (D-050). `make_client` chooses the client by the server's address.
- `stop.hpp`: `StopFlag`, which ends a run, a request or an analysis from another thread.

## How it fits in
The agent and the caption analyzer use it. Depends only on `src/document/`, for JSON values.

## Gotchas
- To stop an agent run, give the same `StopFlag` to `AgentOptions` and to the client: the first ends it between steps, the second during a request.
- An answer may take until the deadline and is never asked for again because it is slow. So give every request a deadline that fits: captions have 90 s each.
- The clients never put the token in an error message. Keep it that way.
- Every answer is streamed (D-046). `on_writing` is called from inside libcurl, many times a second, on the thread of `complete`. Keep it short.
- An answer that broke off is asked for again, and the parts of the first are dropped. `Writing::attempt` tells them apart.
- `LlmResponse::usage` can be absent: not every server counts.
- Messages have OpenAI's form everywhere. Only `ClaudeClient` knows another one. It also needs `LlmResponse::blocks` back unchanged: the answer with Claude's thinking, signed. Anthropic refuses a conversation in which something before such a block was changed.
- The count of Claude's thinking tokens is a beta. If Anthropic ends it, the request is refused once and then sent without it.
