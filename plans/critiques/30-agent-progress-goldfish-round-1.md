# Goldfish review of plan 30, round 1

**Reviewed:** working-tree file `plans/30-agent-progress.md`, git blob `412406e63cdcd8247822ccbc115e5105f08456e4`, on commit `094230e` with uncommitted changes in `src/model`, `src/analysis`, `evals` and `tests`, 2027-01-01. Fresh session.
**Scope:** the whole plan, steps a to e, with plan 20 step a. The app was not built, no test was run and no model was asked. For step e I read Anthropic's public documentation on 2027-01-01.

**Status of the findings:** all are worked into the plan, except bringing plan 20 in line with the code (minor 1): plan 30 says that the code is right.

## Verdict: changes needed

Seven blocking findings: two in step a, two about the count (steps a and b), three in step e. The design holds. Steps c and d have no blocking finding of their own, but build on a and b.

| Step | Could I start now? | Findings |
|---|---|---|
| a The model client streams and counts | no | blocking 1, 2, 3; minor 1 to 4 |
| b Progress, command line, evaluations | no | blocking 3, 4; minor 5 |
| c The window | yes, once b is built | none |
| d The agent's own sentence | yes, once c is built | minor 6, 7 |
| e Claude through its own API | no | blocking 5, 6, 7 |

## 1. Comprehension

- **Step a.** Every request asks for a stream. curl gives pieces to `StreamParser` on the thread of `complete`. The parser builds an `LlmResponse` and counts the bytes of text, tool calls and thinking. After each piece the client calls `on_writing`. Exact counts come near the end and land in `LlmResponse::usage`. Each retry has a new parser.
- **Step b.** One `ProgressTracker` per run, on the run's thread. Shown is: exact counts of finished calls, plus what the last call sent, plus bytes / 4.5. When the call ends, its exact count replaces the estimate. The activity comes from a table and changes when a new tool call appears. A failed or stopped call adds its estimate if anything had arrived. The review round counts even if its result is thrown away.
- **Step c.** The run's thread stores the newest state under a mutex. The 250 ms clock of the UI thread copies it and emits one signal. Rows change only when a run starts or ends. Ended turns keep a count, with details on hover.
- **Step d.** A prompt rule asks for one sentence before the tool calls. If its first line passes a filter, it replaces the table's text for that answer.
- **Step e.** A second client for `api.anthropic.com`, chosen by host. It translates messages, keeps the content blocks for the next request, adds up estimated thinking tokens and switches on caching.
- **Left out:** a list of steps, prices, limits, saved counts, tokens of captions, showing the thinking.

**Questions from the documents alone**
- What does the number do when an answer breaks off and is asked for again? (finding 3)
- How does the client know which errors of the parser to retry? (finding 1)
- Is step a of plan 20 built? (minor 1)
- Which `max_tokens`, which API version, and where do the cache marks go? (finding 7)

**Runs traced**

| Run | Result |
|---|---|
| Two tool rounds | Works, if the estimates are low (finding 4) |
| Stopped mid-answer | Works: curl ends, `complete` throws, `broke_off` adds the estimate, `so_far` carries it |
| Refused key | Works: no 2xx, no `writing`, 0 tokens |
| Server without usage | Works, marked `estimated` |
| Retry after a broken stream | The number falls and the first attempt is lost (finding 3) |
| Review round thrown away | Works: `before` takes over `usage`; a stop in that round throws with the full count |
| Claude with tools, frames and thinking | The third batch of frames makes the next request fail (finding 5) |

## 2. Blocking findings

### 1. The client can't tell which errors to retry (§4.1)

**Evidence**
- `feed` throws the same `LlmError` for an `error` chunk and for an answer that is no stream.
- The spec retries the first and not the second. An exception from `on_writing` must not be retried either, and it takes the same way out through `std::exception_ptr`.

**What goes wrong:** the implementer has to compare error texts or invent an interface.

**Fix:** an error chunk is not an exception. Replace its sentence under "Errors" with:
> "A chunk with `error` ends the answer: the parser keeps its text, `const std::optional<std::string>& error() const`, and ignores what follows. The client treats it as a failing server: it retries, and after the last attempt throws "the model server answered with an error: …". Whatever `feed` or `on_writing` throws is never retried."

### 2. An answer without a line end is never recognised (§4.1)

**Evidence**
- "Lines end with `\n` or `\r\n`", and the unfinished rest is kept for the next piece. None of the four functions says that the input is over.
- The existing test `RejectsAnswersThatAreNotAReply` sends `<html>` without a line end and expects "the model server's answer is not a chat completion". A server that ignores `stream` sends one JSON object, usually also without a line end.

**What goes wrong**
- `feed` never sees a line, so nothing is thrown. The answer isn't `finished`, counts as broken off, and is asked for three times. The spec says that an answer that isn't a stream is not retried.
- A last `data:` line without a line end is lost too. It can hold the usage.

**Fix:** add a fifth function:
> "`void end();` The input is over: reads the rest as a last line. Throws like `feed`. The client calls it after a transfer that curl finished, before it asks `finished()`."

Add the cases "`<html>`, a whole JSON answer, and a last `data:` line, each without a line end" to the tests.

### 3. A retry makes the number fall and loses tokens (§4.1, §4.2)

**Evidence**
- "Each attempt has a new parser, so nothing of a broken answer is left." So `Writing::bytes` starts at 0 again within one call of `complete`.
- `ProgressTracker` sees only `Writing`. It can't know that a new attempt began, and `broke_off` is called only when `complete` throws.
- §2 point 5 says "One number, always rising". Point 6 gives falling numbers and uncounted tokens as the reason to build plan 20 first.

**What goes wrong:** after 3,000 written tokens and a broken connection the number drops by 3,000. The first attempt, about 16,000 sent tokens included, is in no count.

**Fix**
- `Writing` gets `int attempt = 0;` ("counts up when an answer that had begun is asked for again"). `ChatClient` sets it.
- In `ProgressTracker::writing`: "If `attempt` changed, the one before broke off: first do what `broke_off` does." The run is then `estimated`. The number of tool calls seen starts at 0 again, so that the activity follows the new answer.
- Test: two attempts within one call; the total never falls and holds both.

### 4. "Always a little low" isn't true, so the number can fall (§2 point 5, §4.2)

**Evidence**
- What a call sends is estimated as what the call before it sent. But `run_agent` replaces all but the newest two batches of frames with one line (`kKeepImageMessages`, `src/agent/agent_loop.cpp`). A batch has 1 to 8 frames. If a batch of 8 goes and one of 1 comes, the next call sends less than the one before.
- The measurements cover only the bytes of the *request* (4.03 to 4.43 per token), with one model and one set of English projects. Nothing was measured for written text or for Claude. Plain prose can have more than 4.5 bytes per token, and so can other alphabets, where a letter takes two or three bytes.

**What goes wrong:** the exact count pulls the number back. That breaks "a token count that rises during each answer", and the test "the total never falls" passes only because its numbers were chosen for it.

**Fix:** make it a rule and not a hope:
> "`AgentProgress` has `std::int64_t tokens` instead of `usage`. The tracker never reports less than it reported before: `tokens = max(tokens, total)`. `AgentResult::usage` stays exact, so the count of an ended turn can be slightly below the last live one."

The window needs only the total, so this is also less to copy. The test uses one call whose exact count is below its estimate.

### 5. Claude refuses the conversation after the third look at frames (§4.5)

**Evidence**
- The spec says that thinking blocks must go back unchanged. Anthropic's rule is wider: a check fails "if `system`, `tools`, or an earlier message changed after Claude produced a block" ([prefix checks](https://platform.claude.com/docs/en/build-with-claude/preserved-thinking/prefix-checks)). For Claude Sonnet 5.6, the app's default model, the result is a 400 error; for Haiku 5.5 a possible one. Replacing an old image counts as a change ([shorten or clear old results and images](https://platform.claude.com/docs/en/build-with-claude/preserved-thinking/change-tools-or-instructions)).
- `run_agent` does exactly that with the oldest frames as soon as there are three batches.

**What goes wrong:** with "the agent sees images" on, a run that calls `view_frames` in three rounds fails with HTTP 400. A 400 isn't retried, so all its work is lost. Even where it isn't refused, the change makes the prompt cache useless from that message on.

**Fix:** in §4.5:
> "Claude refuses a conversation in which an earlier message was changed. So `run_agent` leaves old frames in place once an answer had `blocks`. At most 6 looks with 8 frames each can gather. Test in `agent_test.cpp`: three rounds of `view_frames` with `blocks` leave all earlier messages as they were; without `blocks` the oldest frames go, as today."

### 6. If the beta header ends, the app stops working with Claude (§4.5)

**Evidence**
- The spec itself says "the header is a beta and can change".
- An unknown beta name gets HTTP 400: "Unexpected value(s) … for the `anthropic-beta` header" ([beta headers](https://platform.claude.com/docs/en/api/beta-headers)).
- The list of refused fields that moves to `http_stream` names fields of the request body, `temperature` and `stream_options`. `ClaudeClient` sends neither.

**What goes wrong:** the day the name is withdrawn, every request to the app's default server fails, for the sake of a progress number.

**Fix:**
> "The header is an entry of the same list: a 400 whose text names `anthropic-beta` leaves it out from then on and asks again at once. The number then stands still while Claude thinks; everything else works."

Add the test: refused header, second request without it, answer returned.

### 7. The request to Claude isn't specified enough (§4.5)

What an implementer would have to guess, and what I suggest:

| Missing | Why it matters | Suggestion |
|---|---|---|
| The value of `max_tokens` | It covers thinking and answer together. Too low cuts tool calls off. | 32,000. Claude's current models allow 128,000. An answer that stops with `max_tokens` is treated as `finish_reason: length` is today. |
| Address and headers | `anthropic-version` is required | `POST <base_url>/messages`, `anthropic-version: 2026-10-21`. `Authorization: Bearer` stays, so `post` needs only extra headers as a parameter. |
| Where the cache marks go | "as Anthropic's documentation then says" leaves the design open | One `"cache_control": {"type": "ephemeral"}` at the top level of the request. The mark then moves along with the conversation by itself. |
| How `blocks` come about | "As the server sent it" isn't possible in a stream: they arrive in pieces | The parser builds them by index from `content_block_start` and the text, thinking, signature and input deltas. It keeps empty `thinking` blocks and `redacted_thinking`. Unknown event types are skipped. |
| A tool call whose arguments aren't whole JSON | `tool_use.input` must be an object | `{}` in `blocks`; `ToolCall::arguments` keeps the text, so the tool answers with the usual error. |
| When `finished()` is true | There is no `[DONE]` | At `message_stop`. |
| What `bytes` counts | A signature is long and isn't written text | Text and tool input only, never `signature` or `data`. |
| A user message without frames after tool results | After frames are omitted it is plain text; the spec names only messages with frames | "Any user message right after `tool` messages joins them." |

## 3. Minor findings

1. **Step a of plan 20 is already in the working tree, in another form (§2 point 6, tracking).** `ChatEndpoint` has `connect_timeout` and no `timeout`, and `caption_shots` gives each shot its own 90 s. Plan 20 §4.1 still describes an optional `timeout` and `Reply::timed_out`, and its table says `draft`. Someone who follows plan 30 would build it a second time. **Fix:** bring plan 20 §4.1 and its table in line with the code, and write here: "built; see `src/model/chat_client.*`".
2. **A whole answer can be thrown away (§4.1).** If the connection fails or the time runs out after the `finish_reason`, curl reports an error, and "retried as a failing server" would ask again. **Fix:** "If the parser is `finished()`, its answer counts, whatever curl says." Also, a connection lost in the middle would be reported as "could not reach the model: …"; use "the model's answer broke off" whenever a 2xx answer had begun.
3. **The list of refused fields is shared between threads (§4.1).** Four caption workers use one client. Today `exchange(false)` lets only the first refused request try again; the others fail. **Fix:** say that "still sent" is a `std::atomic<bool>`, and that each request remembers which fields it sent and decides by that.
4. **Two tests need more than the text says (§4.1).** "`on_writing` sees the tool's name before its arguments are whole" can't be tested with today's `Server`: it writes the whole reply at once, and `on_writing` comes once per piece. **Fix:** let a reply have several parts, the next one sent only after the test allows it (no sleeping). `stream_parser_tests` should be `ONE_PROGRAM`, as [tests/AGENTS.md](../../tests/AGENTS.md) asks for many short tests; `chat_client_tests`, the named example, isn't.
5. **Which calls report (§4.2).** The spec says that `writing` reports, and not whether `answered`, `broke_off` and `working_on` do. Without it, the exact count shows only when the next answer begins. Nor is it clear what "anything arrived" means for a stream that has only comments or an empty first chunk. **Fix:** "All four report. Something arrived if `writing` was called; the client calls it only after a `data:` line with a chunk." Also state that `result.usage` is set before `check()`, because `fail` copies `result`.
6. **The first line can be empty (§4.4).** Models often begin with a line break. **Fix:** "the first line that isn't empty, without spaces around it".
7. **The evaluations (§4.4, §4.5).** "Before and after, as evals/AGENTS.md says" contradicts that file: it asks for one full run per plan, at the end, and only the affected cases after a change to a prompt. The plan asks for four full runs and one with Claude. **Fix:** take the 40 of 44 from the measurements as "before" for `eval_agent`; say which cases of `eval_footage` are run; one full run at the end.
8. **Left out of §4.6.** P5 has no step for `DECISIONS.md` (it belongs to step c), and `tests/AGENTS.md` is missing from the list although two test files are new.

## 4. Claims that I checked and that hold

- There are four fake models in `tests/`. `LlmClient::complete` is called by the agent, by captions and by the test in Settings only.
- `refresh()` compares whole documents while a review is open (`AgentController::row`), so live values outside `TurnRow` are right.
- `this` outlives the run's callbacks: the destructor stops the thread and waits for it.
- The new includes keep to `tests/layers_test.cpp`.
- Anthropic's documentation confirms the header, `estimated_tokens` (also null), empty thinking text by default, thinking without a `thinking` field for both default models, cumulative counts in `message_delta`, and `sent` as the sum of three fields. Its OpenAI-compatible address has no prompt caching and always empty `prompt_tokens_details`.
