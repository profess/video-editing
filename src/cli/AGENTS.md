# src/cli/

## Purpose
`editor-cli`: the agent and the analyzers without the app, for the evaluation scripts and for debugging (D-008).

## Contents
- `main.cpp`: the commands. Each writes one JSON object to standard output.

## `editor-cli agent < request.json`
Runs the agent on a project and prints the edited project. It saves nothing.

| Request field | Meaning |
|---|---|
| `document` | the project document (required) |
| `prompt` | what the user asks for |
| `revise` | instead of `prompt`, to change an earlier proposal: `{root_prompt, feedback[], previous_reply, previous_operations[], stale}` |
| `assets` | list of `{id, duration_ms, width, height, fps_num, fps_den, has_audio, has_video, original_filename}`, for a picture also `is_still` and `transparent_permille` |
| `footage` | asset id to its `layers`, as `analyze` prints them |
| `media` | asset id to its file. If given, the agent may look at frames |
| `mode` | `apply` (default) or `propose` (Plan mode) |
| `brief` | what the user wrote about the whole project; empty by default |
| `review` | whether the agent gets a round to fix likely mistakes; default true |
| `max_llm_calls`, `max_view_calls`, `timeout_s` | limits; default 16, 6 and 300 |

The answer is `{ok, error, reply, document, operations, llm_calls, usage, looked_at, issues, reviewed}`. `usage` are the tokens of the run, `{sent, cached, written, estimated}`; `cached` is a part of `sent`. `issues` are likely mistakes the run left (`rule`, `item_id`, `start_ms`, `end_ms`, `message`, `key`). If the run fails, `ok` is false, `error` is `{code, message, last_message}` with code `step_limit`, `timeout` or `llm_error` (`stopped` exists too, but only the app stops runs), and the rest says how far it got.

## `editor-cli analyze <media file>`
Prints `{facts, layers}`. `layers` has `silences`, `transcript`, `shots` and `captions`, each `{status, data, error, version}`. A layer whose model is missing stays `pending`.

## `editor-cli retakes < index.json`
Takes what `analyze` printed, puts the whole file on an empty timeline, and prints `{groups: [{takes: [{start_ms, end_ms, text, cut_start_ms, cut_end_ms}]}], total}`. For testing on real recordings (plan 14 §4.6).

## `editor-cli make <media file> <recipe> <start ms> <end ms> <folder>`
Makes a file from a part of an original as the app does in the background ([src/processing](../processing/AGENTS.md)), for measuring and for looking at the result. The recipe is that of `recipe_of`, such as `"noise=30;stabilise=50"` or `"voice=100"`. Prints `{path, starts_at_ms, seconds, bytes}`. A file that is in the folder already isn't made again.

## Exit codes
0: an answer was printed, also for a failed run (`ok: false`). 1: the request or the file can't be read; the reason is on standard error. 2: wrong usage.

## Settings
From the environment only; it doesn't read `.env`: `NRP_BASE_URL`, `NRP_API_KEY`, `LLM_AGENT_MODEL`, `LLM_VISION_MODEL`, `WHISPER_CPP_MODEL`, `WHISPER_CPP_VAD_MODEL` (see `.env.example`).

## How it fits in
`evals/desktop_agent.py` runs it for the evaluations ([evals/AGENTS.md](../../evals/AGENTS.md)). A developer tool: it takes a model key, so it must not ship with the app (plan 12, D4).
