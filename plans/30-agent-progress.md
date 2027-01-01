# 30: What the agent is doing, and how many tokens it uses

From ideas [I-6 and I-7](ideas.md).

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | implementing |
| goldfish | passed |
| reviewed_revision | git blob `c9fbbec3b78d718787d1dcaf3192791d715f9fec` (before its minor findings were worked in) |
| review_evidence | [Round 1](critiques/30-agent-progress-goldfish-round-1.md), changes needed; [round 2](critiques/30-agent-progress-goldfish-round-2.md): passed, with five minor findings, worked in as the report proposes. Both 2027-01-01. |
| blocked_by | none |
| next_action | With a Claude key: the check by hand of step e. [Results](results/30-agent-progress.md) |

| Step | Content | Status | Depends on |
|---|---|---|---|
| a | The model client streams and counts | built | nothing ([plan 20](20-faster-montages.md) step a is built) |
| b | The agent reports its progress; command line and evaluations | built | a |
| c | The window | built | b |
| d | The agent's own sentence | built, without the rule in the prompt: it failed its check | c |
| e | Claude through its own API: the count rises while it thinks | built, not tried with Claude | c; not d |

**Read first:** the root [AGENTS.md](../AGENTS.md) and the AGENTS.md of `src/model`, `src/agent`, `src/app`, `src/cli`, `evals` and `tests`; also the [measurements](results/30-agent-progress-measurements-2027-01-01.md). All paths are from the repo root.

## 1. Problem

While the agent works, the panel shows a spinner and the seconds. Nobody can tell what it is working on, whether anything still arrives, or what it costs. The servers send exact token counts; `src/model/chat_client.cpp` ignores them.

**Done when**

- the running turn shows in a few words what the agent is working on, and a token count that rises during each answer, also while the model thinks, on NRP and on Claude (the user asked for this on 2027-01-01);
- every ended turn, also a failed or stopped one, shows its tokens, and on hover how many were sent, cached and written;
- `editor-cli` and the evaluations report the same counts;
- a run makes no more model calls than before, and its progress doesn't rebuild the conversation.

**Not included:** a list of all steps, edits on the timeline while the agent works, prices, limits, totals per project, tokens of shot captions, better error texts, Markdown in answers. The conversation isn't saved today, so neither are the counts.

## 2. Technical plan

What the measurements say, and what follows from it:

1. **Stream every answer.** A call takes 9 s in the middle and up to 115 s. Without streaming the count would jump about twice per run. There is one way to ask and one parser, for the agent, captions and the test in Settings alike.
2. **The app says what is happening, not the model.** The model wrote a sentence for the user with 0 of 49 tool calls. So each tool has a short text ("Cutting out parts"), shown as soon as its name arrives, while its arguments are still being written. This always works and costs nothing.
3. **The agent's own sentence is shown if there is a usable one.** Step d's prompt rule failed its evaluation and was removed; the filter still accepts an unsolicited sentence. It may be missing at any time. It comes in the same answer as the tool calls, so it needs no extra call.
4. **Thinking is counted, never shown.** It is long and full of ids. NRP sends it, so the count rises with it. Claude's doesn't arrive at the OpenAI-compatible address, and the number would stand still; Anthropic's own API sends counts instead (step e).
5. **One number, always rising.** Exact counts come at the end of each call. Until then, the count is the exact sum so far, plus an estimate of what this call sent and has written. The estimate is a little low on purpose. Where it is too high after all (old frames were left out, another language), the number waits until the exact count has caught up; it never goes back.
6. **Nothing is lost when a call is asked for again.** What a broken attempt wrote stays in the count, as an estimate. Since step a of plan 20 a slow answer is no longer thrown away: `ChatEndpoint` has a `connect_timeout` and no limit for the answer, and `caption_shots` gives each shot 90 s. Where plan 20 §4.1 describes it differently, the code is right. Don't change either.

**How it flows:**

```
server ─chunks─▶ StreamParser ─▶ ChatClient ─on_writing─▶ ProgressTracker ─on_progress─▶ AgentController
                 (src/model)                              (src/agent, run's thread)      keeps the newest under a mutex;
                                                                                         its clock reads it 4 times a second
```

**Why it stays fast:** a chunk costs one small parse and one short lock. The window takes the newest state at the tick it already has every 250 ms, so 50 chunks a second don't become 50 events. The live values are properties of `AgentController` and not part of `TurnRow`: changing a row goes through `refresh()`, which compares whole documents when a review is open.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| No streaming, count after each call (I-6 as first written) | Far less code, but the number stands still for 9 to 115 s, and the text would name a tool only when it is already done. |
| A second, small model sums up the thinking | More calls, tokens and waiting, and there is no thinking to read from Claude. |
| A tool `say` for the model | Small models call it alone, which costs a whole round of about 16,000 tokens. |
| A parameter `reason` on every tool | Makes each of the ~45 definitions longer, and rule 3 wants them to match the operations. |
| Show the thinking itself | See point 4. It would also break idea I-3: nothing that reveals how the app works inside. |
| A queued call to the window per chunk | Needs its own brake. Reading at the clock's tick is the brake. |
| Two numbers all the time (sent, written) | More exact, harder to read. They are in the hover text. |
| A text field on each of the three kinds of tool | Would touch some 45 files for words only the window needs. One table and a test that it is complete do the same. |

## 4. Detailed implementation

**Changed afterwards:** the number counts new tokens, without cached ones (D-051), and the tools are described differently (D-052). §2 point 5, §4.2 and P2 describe the sum from before.

**Built differently in five places:**

- `post`, the retries and the list of refused parts are a base class of both clients, `StreamingClient` in `src/model/streaming_client.hpp/.cpp`, not `http_stream`. It also holds `ChatEndpoint`.
- `StreamParser` reads the lines and is the base class of two small parsers, one in each client's file. `writing` takes the number of the attempt.
- `make_client` is in `claude_client.hpp`.
- The prompt doesn't ask for a sentence (step d): the rule failed its check and was taken out, as §4.4 says. A sentence that a model writes unasked is still shown.
- The activity wraps to at most three lines instead of being cut off after one: a sentence of 15 words doesn't fit the panel.

### 4.1 Step a: the model client streams and counts

**`src/model/llm.hpp`:**

```cpp
/// Tokens of one or more model calls.
struct TokenUsage {
  std::int64_t sent = 0;
  /// Part of `sent` that the server had in its cache. 0 also if it doesn't say.
  std::int64_t cached = 0;
  /// Thinking included.
  std::int64_t written = 0;
  /// At least a part is an estimate.
  bool estimated = false;

  std::int64_t total() const { return sent + written; }
  TokenUsage& operator+=(const TokenUsage& other);
};

/// An answer while it arrives.
struct Writing {
  const LlmResponse& so_far;
  /// Of everything written in this attempt: text, tool calls and thinking.
  std::size_t bytes = 0;
  /// Counts up when the client asks again within one `complete`. `bytes` then begins at 0.
  int attempt = 0;
};
using OnWriting = std::function<void(const Writing&)>;
```

- `LlmResponse` gets `std::optional<TokenUsage> usage = std::nullopt`, last. Absent if the server sent none.
- `LlmClient::complete` gets a fourth parameter `const OnWriting& on_writing`, which may be empty. It is called on the thread of `complete`, after each piece that held at least one `data:` chunk, and never before the first. No default value, since the function is virtual: `caption_shots` and `ModelSettings::test` pass `{}`. The four fake models in `tests/` get the parameter.

**New `src/model/stream_parser.hpp/.cpp`:** turns the bytes of a streamed answer into an `LlmResponse`. No curl, no threads. The structs in `chat_json` move here.

```cpp
class StreamParser {
 public:
  /// Any piece of the stream; lines may be cut anywhere. Returns whether at least one `data:` chunk
  /// was read. Throws LlmError if it is no stream.
  bool feed(std::string_view bytes);
  /// Nothing more comes: reads what is left as a last line. Throws if it was no stream at all.
  void end();
  /// What the server said went wrong, in an `error` chunk; empty if nothing.
  const std::string& error() const;
  /// The answer is whole: a finish_reason or `[DONE]` came.
  bool finished() const;
  /// Everything so far.
  Writing writing() const;
  /// The whole answer. Throws LlmError "model returned no choices" if there was none.
  LlmResponse take();
};
```

- **Lines** end with `\n` or `\r\n`. Only those that begin with `data:` count, with or without a space after it. Others (`event:`, comments with `:`, empty ones) are skipped. Keep the unfinished rest of a line for the next piece; don't search what was already read again.
- **A chunk** has `choices` (may be empty or missing), `usage` (may be null) and `error`. Of the first choice: `delta.content`, `delta.tool_calls`, `finish_reason`, and for counting only `delta.reasoning` or `delta.reasoning_content`.
- **Tool calls** are put together by `index`. Look the index up among those seen; never use it as a size, it is untrusted. Without an index, a piece with an `id` begins a new call and one without continues the last. Empty arguments become `{}` in `take`.
- **Usage** can come after the `finish_reason` and with empty `choices`, so read on until `[DONE]` or the end. The last one wins. `cached` is `prompt_tokens_details.cached_tokens`.
- `content` stays absent if no text came.
- **Errors:** a chunk with `error` doesn't throw: its text (at most 300 characters, as in `describe`) is kept for `error()`. A `data:` line that isn't JSON, or a first line that isn't part of a stream (`<html>`, a whole JSON answer), throws "the model server's answer is not a chat completion". `end` matters here: such a body often has no line end. But a last line that begins with `data:` and isn't whole JSON is where the connection broke: `end` leaves it out and doesn't throw.

**`src/model/chat_client.cpp`:**

- The request gets `stream: true` and `stream_options: {"include_usage": true}`.
- `collect` asks curl for the status (`CURLINFO_RESPONSE_CODE`): with 2xx it feeds the parser and, if `feed` returned true, calls `on_writing` once; otherwise it collects the body for the error text. The limit of 16 MB counts all bytes. **No exception may leave it**, because curl is C: keep it as `std::exception_ptr`, return 0, and throw it again after `curl_easy_perform`.
- Each attempt has a new parser, so nothing of a broken answer is left.
- **After the transfer,** in this order:
  1. What `feed` or `on_writing` threw is thrown again. Otherwise call `end()`, if a 2xx answer had begun and curl finished without an error; after an error of curl, what is left of a line is dropped. None of these exceptions is retried.
  2. If the answer is `finished()` and has no `error()`, it counts, whatever curl says about the connection.
  3. Otherwise it is retried as a failing server is today: an `error()`, or an answer that broke off. After the last attempt the message is "the model server answered with an error: …" or "the model's answer broke off". "could not reach the model" is only for a server that sent no 2xx answer. Stopping and the deadline end it as today.
- **Fields a server refuses:** `takes_temperature_` becomes a small fixed list, each entry with its name and a `std::atomic<bool>` for whether it is still sent: `temperature` and `stream_options`. Each request remembers which it sent. A 400 or 422 whose text names one of those leaves it out from then on and asks again at once, at most once per entry. So four caption workers that are refused at the same time all ask again. Without `stream_options` the counts are estimates.

**Tests:** new `tests/stream_parser_test.cpp`, in `CMakeLists.txt` as `add_suite(stream_parser_tests … ONE_PROGRAM)`, table-driven: the same stream fed whole, byte by byte, and with `\r\n`; thinking, text and a tool call in turn; two tool calls with mixed pieces, with and without `index`; an index of 10⁹; usage after the end, null, and missing; an error chunk; a stream that breaks in the middle of a `data:` line; `<html>`, a whole JSON answer and a last `data:` line with the usage, each without a line end. In `chat_client_test.cpp` the replies become streams through one helper, and `Server` can send a reply in parts, each one only after the test allows it. New there: `on_writing` sees the tool's name before its arguments are whole; a broken answer and an error chunk are asked for again, with `attempt` 1; an answer that was finished when the connection broke counts; one with only `: wait`, shorter than its `Content-Length`, is asked for again; `stream_options` is left out if refused; an exception from `on_writing` reaches the caller.

### 4.2 Step b: the agent reports its progress

**New `src/agent/progress.hpp/.cpp`:**

```cpp
/// How far a run is.
struct AgentProgress {
  /// What it is working on, for the user: "Cutting out parts". Empty until that is known.
  std::string activity;
  /// Used so far, partly estimated. Never less than in the report before.
  std::int64_t tokens = 0;
};
using OnProgress = std::function<void(const AgentProgress&)>;

/// What a tool does, in a few words. Empty for an unknown one.
std::string activity_of(const std::string& tool);

/// Adds up the tokens of a run and says what it is working on.
class ProgressTracker {
 public:
  /// `first_request_bytes` is the size of the first request as JSON.
  ProgressTracker(std::size_t first_request_bytes, OnProgress on_progress);
  /// For the model client, during a call.
  void writing(const Writing& writing);
  /// A call ended with this, or broke off. Returns the usage of the run so far.
  TokenUsage answered(const std::optional<TokenUsage>& usage);
  TokenUsage broke_off();
  void working_on(std::string activity);
};
```

- **Estimate:** `kBytesPerToken = 4.5` for sent and written. What a call sends is estimated as what the call before it sent; for the first call, `first_request_bytes / 4.5`. That request has no images, whose bytes would say nothing about tokens.
- All four functions report. `tokens` is the larger of what was reported last and the newest sum.
- `writing` reports the finished calls plus this estimate. If `attempt` changed, it first adds the attempt before as `broke_off` does, and the number of tool calls seen begins at 0 again. `answered` adds the server's count, or without one the estimate, marked `estimated`.
- `broke_off` adds the estimate if `writing` was called in this attempt, otherwise nothing: a refused key costs nothing.
- **Activity:** follows `activity_of` the newest tool, including when its name arrives after its id without growing the number of calls. An unknown or not-yet-received name leaves the prior activity in place, also while the model thinks about the next step. Text without a tool call never becomes the activity: it is the answer, and arrives as such.

**`src/agent/agent_loop.*`:** `AgentOptions` gets `OnProgress on_progress`, `AgentResult` gets `TokenUsage usage`. The loop makes one tracker (sizes from `rfl::json::write` of messages and tools, which is what the client sends), gives `writing` to `complete`, and sets `result.usage` from `answered` or, in the `catch`, from `broke_off`. Both before `check()` and `fail()`, because `fail` copies `result`. Before the review round: `working_on("Checking the edit")`. If the result of that round is thrown away, `before` takes over `usage` as it does `llm_calls`.

**The texts** (at most 40 characters, no dots, no names of tools or ids):

| Tools | Text |
|---|---|
| `get_project`, `get_clips`, `find_texts` | Looking at the timeline |
| `get_transcript`, `find_in_transcript` | Reading what is said |
| `get_silences`, `cut_silences` | Looking for pauses, Cutting the pauses |
| `find_fillers`, `cut_fillers` | Looking for filler words, Cutting the filler words |
| `search_footage`, `get_asset_footage` | Searching the footage |
| `view_frames` | Looking at the picture |
| `get_beats`, `find_highlights` | Listening for the beat, Looking for highlights |
| `remove_ranges`, `split_at_shots`, `make_captions` | Cutting out parts, Splitting at the shots, Making captions |
| every other operation in `operations()` | one each in the same style: "Placing clips", "Adding a text", "Changing the sound and look" |

**Command line and evaluations:** `AgentAnswer` in `src/cli/main.cpp` gets `usage`, also for failed runs. `evals/desktop_agent.py`: `AgentResult.usage`, saved by `RunLog` for passed and failed runs (`kept`), and one line in `summary()`: the median per run of sent, cached and written tokens. The evaluations can then show what a change to the prompt or the tools costs.

**Tests** (`tests/agent_test.cpp`): every tool of `tool_definitions(true)` has a text of at most 40 characters. `FakeLlm` can send `Writing` before it answers: the activity changes with the tool's name, stays during the next call, and isn't the final answer; the total never falls over a run of three calls with real-looking counts; without usage it is `estimated`. An exact count below its estimate doesn't pull `tokens` back, but `result.usage` is exact. Two attempts in one call: both are counted. A stopped run keeps its usage in `so_far`; a refused first call has 0. The review round counts even if it is thrown away.

### 4.3 Step c: the window

**`src/app/conversation/agent_controller.*`:**

- `std::mutex progress_mutex_` guards `AgentProgress reported_`. The run's `on_progress` only stores there. `progress_` is the copy of the UI thread. Clear both before the thread starts.
- The clock's tick copies `reported_`, and emits `progressChanged` once if the seconds, the activity or the total changed. This signal replaces `elapsedChanged`.
- New properties next to `elapsedSeconds`: `QString activity`, `qint64 tokens`.
- `fail` also takes the `TokenUsage` of `AgentFailed::so_far` and gives it to `Conversation::fail`, which puts it in `result.usage`. Nothing else of a failed run is kept.
- `TurnRow` gets `qint64 tokens` and `QString tokenDetails`, set for ended turns only: "Sent 31,200 (27,000 cached) · Written 940". Leave the brackets out if `cached` is 0. Begin with "About: " if `estimated`.

**`src/app/qml/conversation/AgentTurn.qml`,** running turn: two lines next to the spinner.

```
◌  Cutting the pauses                               [stop]
   14 s · 32,140 tokens
```

- First line: `agent.activity`, or "Thinking…" while it is empty. Plain text, one line, cut off with "…".
- Second line, a `Caption`: seconds and tokens, the number in the format of the user's language. In Plan mode a third line keeps "You can keep editing; edits made now will mark the proposal out of date."
- **Ended turn:** a `Caption` "32,140 tokens" under the answer, hidden if 0, with `tokenDetails` as its tooltip. A `ReviewCard` takes the place of the answer while a proposal is open, so it gets the same caption. Make it one small file, `TokenCount.qml`, in the same folder.

**Tests** (`tests/app_agent_test.cpp`): with the script on `hold` after a `Writing`, `activity` and `tokens` arrive without a change to the rows (`dataChanged` of the model isn't emitted); an ended, a failed and a stopped turn have their tokens; a second run starts at 0. `window_test.cpp` checks that QML gives no warnings with a running and an ended turn.

### 4.4 Step d: the agent's own sentence

**Final implementation:** the prompt experiment below was rejected after evaluation. The original prompt remains; the sentence filter and app-authored fallback are built. See the [results](results/30-agent-progress.md).

- **`src/agent/prompts/system_v4.md`,** after the rule about the reply: "Whenever you call tools, first write one short sentence in the same answer for the user: what you are doing now and why, such as "Looking for the pauses so I can cut them." At most 15 words, no ids, tool names or milliseconds. It never replaces the tool calls: an answer without tool calls ends your work."
- **`progress.cpp`:** when the first tool call of an answer begins, its text is complete. Its first line that isn't empty, without spaces around it, becomes the activity if it has at most 120 characters and contains none of `_`, `` ` ``, `{`. It then stays for all tool calls of this answer. Otherwise the tool's text is used, as in step b. Model output is untrusted: the window shows it as plain text only.
- **Tests:** table of texts, kept or not (the results note has real ones); the sentence wins over the tool's text; the next answer without one shows its tool's text.
- **Check:** the one full run of `eval_agent` and `eval_footage` that [evals/AGENTS.md](../evals/AGENTS.md) asks for per plan, after this step. The rule can affect every case, so there is no smaller choice. Compare with the last reports in `plans/results/` of the same model. The rule stays if no case that passed there falls below 4 of 5. Written tokens may rise. If it fails, take the rule out and leave the rest: steps a to c are complete without it.

### 4.5 Step e: Claude through its own API

Anthropic's Messages API sends an estimate of the thinking tokens while Claude thinks, if the request has the beta header `anthropic-beta: thinking-token-count-2026-05-13`. Each `content_block_delta` of type `thinking_delta` can then have `estimated_tokens`: the tokens since the last estimate, or null. The thinking text itself stays empty, which is the default of the models the app uses. The estimates come at irregular intervals, so the number rises in steps. Source: [thinking blocks](https://platform.claude.com/docs/en/build-with-claude/thinking/reference/blocks), read on 2027-01-01, not tried. Read it again before building; the header is a beta and can change.

- **New `src/model/claude_client.hpp/.cpp`:** a second `LlmClient`. The agent and captions don't notice. **New `claude_stream_parser.hpp/.cpp`:** the same functions as `StreamParser`, for the other kind of chunk. `finished()` is true from `message_stop` on. Unknown events and blocks are skipped. `bytes` counts text and tool input, never signatures. An answer without any block is valid, above all after tool results: `take` then gives no content and no tool calls, and the run ends with "Done." as today. It throws only if no `message_start` came. `post`, the retries and the list of refused fields move from `chat_client.cpp` to `src/model/http_stream.hpp/.cpp`, so that both clients share them; neither copies code.
- **Which client:** the server's host decides, never the model's name: `api.anthropic.com` gets `ClaudeClient`, every other one `ChatClient`. One function `make_client(ChatEndpoint, const StopFlag*)` in `src/model/`, called by `ModelSettings` and `src/cli/main.cpp`. The address in Settings stays as it is.
- **Address and headers:** `POST <base_url>/messages`, where `base_url` ends in `/v1` as today. `Authorization: Bearer` stays; `anthropic-version: 2026-10-21`; the beta header above.
- **The beta header is an entry in the list of refused fields,** under the name `anthropic-beta`. Anthropic answers an unknown one with a 400 that names the header. Without this, the end of the beta would stop the app from working with its default server, for the sake of a number.
- **Request:** the messages stay in the OpenAI form everywhere else, and the client translates them:
  - the system message becomes `system`; tool definitions become `name`, `description`, `input_schema`;
  - `tool` messages in a row become one user message of `tool_result` blocks, and a user message right after them (frames, or any text) joins it, after the results;
  - frames become `image` blocks with `base64` data;
  - `max_tokens` is 32,000. It is required and includes the thinking. An answer that ends there is treated as `finish_reason: length` is today;
  - no `thinking` field (it is on by default) and no `temperature` (that version refuses it).
- **Thinking blocks must go back unchanged** with the tool results, or the request is refused. So `LlmResponse` gets `std::optional<rfl::Generic> blocks`: the answer's content, put together by `index` from the deltas, with the empty `thinking` blocks, their signatures, and `redacted_thinking`. `assistant_message` keeps it in the message, and only `ClaudeClient` sets or reads it. Tool arguments that aren't a JSON object stand in `blocks` as `{}`; `ToolCall::arguments` keeps the text, so that `ToolRunner` refuses it as today.
- **Nothing before a thinking block may change,** or Anthropic can refuse the whole conversation with a 400. `run_agent` breaks this today: from the third batch of frames on it takes out the oldest. So it leaves old frames in place once an answer had `blocks`. That is at most 6 looks (`kViewCalls`), and it keeps the cache valid.
- **Counts:** `Writing` gets `std::int64_t thinking_tokens`, the sum of the estimates; `ProgressTracker` adds it to `bytes / 4.5`. The exact counts come with `message_start` and `message_delta` (cumulative). `sent` is `input_tokens` plus the cache's reads and writes; `cached` is the reads.
- **Prompt caching comes with it:** one `"cache_control": {"type": "ephemeral"}` at the top of the request covers tools, system prompt and conversation. Send it only if the request has tools: captions and the test in Settings ask once, and writing to the cache costs extra. It should make every call after the first cheaper and its start faster; measure it.

**Tests:** new `tests/claude_client_test.cpp`: a conversation with tools, results, frames and thinking blocks, translated (compared as JSON); a recorded stream with estimates, text and a tool call, fed whole and byte by byte; null estimates; an empty answer; an error event; no `cache_control` without tools; the header is sent, and left out after a 400 that names it; broken tool arguments; `make_client` by host. `agent_test.cpp`: the total rises with `thinking_tokens` alone; with three rounds of `view_frames`, old frames stay if the answers had `blocks` and go if not.

**Check by hand, with a Claude key:** the same request before and after: seconds, cached tokens, and the longest time in which the number stands still. No evaluation with Claude: it costs money, so the user decides on that separately.

### 4.6 With every step

Root AGENTS.md, step 5: the AGENTS.md of `src/model`, `src/agent`, `src/app`, `src/cli`, `evals` and `tests`, this plan's tracking and the [index](README.md). Results in `plans/results/30-agent-progress.md`. Nothing about Claude could be tried while writing this plan, so run step c by hand on it too. In `DECISIONS.md`, with the next free numbers: P1 with step a, P2 and P3 with step b, P5 with step c, P4 with step d, P6 with step e.

## 5. Decisions

**All confirmed by the user on 2027-01-01** (D-046 to D-050):

| # | Proposal | Instead of | Accepted downside |
|---|---|---|---|
| P1 | All answers are streamed. This takes back a limit of plan 20 (2026-12-29: "streaming answers" left out), because the live count needs it | a count that jumps after each call | a parser of our own; a server that can't stream no longer works |
| P2 | One number with everything sent and written. Each call sends the conversation again, so an average run shows about 33,000 | counting only new or only written tokens | looks high; the hover text explains it |
| P3 | The app words the activity from a table; during a call the count is an estimate that is slightly low | relying on the model | a new operation needs one more line (a test says so) |
| P4 | The agent's own sentence replaces the app's words when it passes the filter | always the app's words | quality depends on the model: 13 of 62 answers with `gemma4-12b` had a usable one; Claude isn't tested |
| P5 | The count stays under every ended turn | hiding it when the run ends | one more line per turn |
| P6 | A second client for Anthropic's own API (step e). It is the only documented way to a count that rises while Claude thinks, and brings prompt caching, which the OpenAI-compatible address doesn't have: each call pays for about 16,000 tokens of prompt and tools again. On NRP, 87 % of what was sent came from the cache | Claude's number standing still while it thinks | a second form of messages to maintain, about as much code as step a; a beta header that can change |
