# src/cli/

## Purpose
`editor-cli`: the agent and the analyzers without the app, for the evaluation scripts and for debugging (D-008).

## Contents
- `main.cpp`: both commands. Each writes one JSON object to standard output.

## `editor-cli agent < request.json`
Runs the agent on a project and prints the edited project. It saves nothing.

| Request field | Meaning |
|---|---|
| `document` | the project document (required) |
| `prompt` | what the user asks for |
| `revise` | instead of `prompt`, to change an earlier proposal: `{root_prompt, feedback[], previous_reply, previous_operations[], stale}` |
| `assets` | list of `{id, duration_ms, width, height, fps_num, fps_den, has_audio, has_video, original_filename}` |
| `footage` | asset id to its `layers`, as `analyze` prints them |
| `media` | asset id to its file. If given, the agent may look at frames |
| `mode` | `apply` (default) or `propose` (Plan mode) |
| `max_llm_calls`, `max_view_calls`, `timeout_s` | limits; default 16, 6 and 300 |

The answer is `{ok, error, reply, document, operations, llm_calls, looked_at}`. If the run fails, `ok` is false, `error` is `{code, message, last_message}` with code `step_limit`, `timeout` or `llm_error`, and the rest says how far it got.

## `editor-cli analyze <media file>`
Prints `{facts, layers}`. `layers` has `silences`, `transcript`, `shots` and `captions`, each `{status, data, error, version}`. A layer whose model is missing stays `pending`.

## Exit codes
0: an answer was printed, also for a failed run (`ok: false`). 1: the request or the file can't be read; the reason is on standard error. 2: wrong usage.

## Settings
From the environment only; it doesn't read `.env`: `NRP_BASE_URL`, `NRP_API_KEY`, `LLM_AGENT_MODEL`, `LLM_VISION_MODEL`, `WHISPER_CPP_MODEL`, `WHISPER_CPP_VAD_MODEL` (see `.env.example`).

## How it fits in
`backend/scripts/desktop_agent.py` runs it for `eval_agent.py --desktop` and `eval_footage.py --desktop`. A developer tool: it takes a model key, so it must not ship with the app (plan 12, D4).
