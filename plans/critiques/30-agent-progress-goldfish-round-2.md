# Goldfish review of plan 30, round 2

**Reviewed:** working-tree file `plans/30-agent-progress.md`, git blob `c9fbbec3b78d718787d1dcaf3192791d715f9fec`, on commit `094230e` with uncommitted changes, 2027-01-01. Fresh session.
**Scope:** the whole plan, steps a to e, mostly what round 1 changed. Nothing was built, no test was run and no model was asked. For step e I read Anthropic's public documentation on 2027-01-01.

**Status of the findings:** all five are worked into the plan.

## Verdict: pass

No blocking finding. All seven blocking findings of round 1 are resolved. Five minor findings are left; two of them come from fixes of round 1. P1 to P5 still need the user's answer.

| Step | Could I start now? | Findings |
|---|---|---|
| a The model client streams and counts | yes | minor 1, 2 |
| b Progress, command line, evaluations | yes, once a is built | none |
| c The window | yes, once b is built | none |
| d The agent's own sentence | yes, once c is built | none |
| e Claude through its own API | yes, once c is built | minor 3, 4 |

Minor 5 is about the index of the plans.

## 1. Comprehension

- **Step a.** Every request is streamed. curl's pieces go to a parser without threads, and after each chunk the client calls `on_writing`. Exceptions are never retried. An error chunk or an answer that broke off is. A finished answer counts even if the connection then fails.
- **Step b.** One tracker per run adds exact counts of finished calls to an estimate of the running one. The shown number never falls; `AgentResult::usage` stays exact. A broken attempt stays in the count as an estimate. The activity comes from a table, by the newest tool name.
- **Step c.** The run's thread stores the newest state under a mutex, and the existing 250 ms clock copies it. Rows change only when a run starts or ends, or the project does.
- **Step d.** One prompt rule. A sentence that passes the filter replaces the table's text for that answer.
- **Step e.** A second client, chosen by host. It translates messages, sends the answer's blocks back unchanged, adds the estimates of thinking, and turns caching on.

**Questions from the documents alone:** when exactly is `end` called after a broken transfer (minor 1), and how does the client know that a chunk came (minor 2)? The source answered neither.

**Runs traced**

| Run | Result |
|---|---|
| Two tool rounds | Works. Each exact count replaces its estimate; the last answer has no tool call and leaves the activity as it is. |
| Stopped mid-answer | Works. curl ends, `complete` throws, `broke_off` adds the estimate before `check` copies `result`. |
| Refused key | Works. 401, no `writing`, 0 tokens, count hidden. |
| No usage from the server | Works, marked `estimated`. |
| Breaks mid-line, then retried | Works. `end` leaves the broken `data:` line out, the answer isn't finished, the client asks again. The next `writing` has another `attempt`, so the first one is added. If the later attempts never begin to answer, `broke_off` still adds the first. |
| Review round thrown away | Works. `before` takes over `usage`. |
| Review round, as sent to Claude | Works. `run_agent` sends the first summary as plain text, so its thinking is left out. It is the newest block at that moment, which Anthropic allows; later blocks were made without it and stay valid. After the round nothing more is sent: a revision starts a new conversation. |
| Claude with tools, several frame batches, thinking | Works. Old frames stay. At most 48 pictures, 384 pixels wide, are far below the limit for a request. |
| 400 that names `anthropic-beta` | Works. The documented error text contains that name; the client asks again without the header. |

## 2. Findings of round 1

| Finding | Status | New problem? |
|---|---|---|
| Blocking 1, which errors to retry | resolved by `error()` and the order "After the transfer" | no |
| Blocking 2, answer without a line end | resolved by `end()` | yes, minor 1 |
| Blocking 3, retry and the count | resolved by `attempt` | no |
| Blocking 4, number can fall | resolved: the larger of old and new is shown | no |
| Blocking 5, third batch of frames | resolved: frames stay once an answer had `blocks` | no |
| Blocking 6, end of the beta header | resolved by the list of refused fields | no |
| Blocking 7, request to Claude | resolved; every row of that table is answered | yes, minor 4 |
| Minor 1, plan 20 | resolved here: plan 30 says that the code is right | no |
| Minor 2, whole answer thrown away | resolved | no |
| Minor 3, refused fields and threads | resolved | no |
| Minor 4, tests | resolved | no |
| Minor 5, which calls report | resolved in step b | minor 2: the parser doesn't support it |
| Minor 6, empty first line | resolved | no |
| Minor 7, evaluations | resolved: one full run after step d, as `evals/AGENTS.md` asks | no |
| Minor 8, left out of §4.6 | resolved | no |

## 3. Blocking findings

None.

## 4. Minor findings

### 1. A connection that breaks early isn't asked for again (§4.1, "After the transfer")

**Evidence**
- Step 1 calls `end()` "if a 2xx answer had begun", also when curl reports a broken connection. Round 1 asked for it only "after a transfer that curl finished".
- `end` "throws if it was no stream at all", and its exceptions are not retried. The exception for a broken last line covers only lines that begin with `data:`.

**What goes wrong:** if the connection breaks or the time runs out after the 2xx header, after a comment line that keeps the connection open, or within the letters `data:`, the message can be "the model server's answer is not a chat completion", without a second try. Today such an answer is asked for again.

**Fix:** in step 1:
> "Otherwise call `end()`, if a 2xx answer had begun and curl finished without an error. After an error of curl, what is left of a line is dropped."

Test: a 2xx answer with only `: wait` that breaks (fewer bytes than `Content-Length`) is asked for again.

### 2. The client can't tell whether a chunk came (§4.1)

**Evidence**
- `on_writing` is called "after each `data:` chunk and never before the first". `feed` returns nothing, and `writing()` can be asked at any time. A first chunk often holds only the role, so `bytes` is 0 then too.
- `broke_off` relies on it: it adds about 16,000 sent tokens if `writing` was called.

**What goes wrong:** the obvious code calls `on_writing` after every piece, also after half a line or a comment.

**Fix:** `bool feed(std::string_view bytes);` with the comment "Returns whether at least one `data:` chunk was read", and in `collect`: "calls `on_writing` once if `feed` returned true". Change "after each `data:` chunk" in `llm.hpp` to "after each piece that held at least one chunk".

### 3. An empty answer from Claude is valid (§4.5)

**Evidence**
- `claude_stream_parser` has "the same functions as `StreamParser`", whose `take` throws "model returned no choices" if there was none. The plan doesn't say what that means for Claude, which has no choices.
- Anthropic documents answers without any content and with `stop_reason: "end_turn"`, "particularly after tool results" ([stop reasons](https://platform.claude.com/docs/en/build-with-claude/handling-stop-reasons)). `run_agent` already handles an empty reply: it says "Done."

**What goes wrong:** if `take` throws for an answer without blocks, the run fails after its edits succeeded, and they are lost.

**Fix:** add to the bullet on the parser:
> "An answer without any block is valid: `take` gives no content and no tool calls. It throws only if no `message_start` came."

Add that case to the tests.

### 4. Shot captions would pay for a cache that nobody reads (§4.5, "Prompt caching")

**Evidence**
- `cache_control` stands at the top of "the request", without a condition, and captions use the same client.
- Each caption request has its own four pictures and is sent once. Writing to the cache costs 1.25 times the normal price, from 512 tokens on with Claude Haiku 5.5, the default for captions ([prompt caching](https://platform.claude.com/docs/en/build-with-claude/prompt-caching)).

**What goes wrong:** the sent tokens of captions that reach the limit cost up to a quarter more, for nothing.

**Fix:** "Only if the request has tools: captions and the test in Settings are asked once, and writing to the cache costs extra." Test: a request without tools has no `cache_control`.

### 5. The index is out of date (`plans/README.md`)

**Evidence:** its row for plan 30 says `not-run`, and "Step a comes after step a of plan 20". The plan says `needs-retest` and that step a of plan 20 is built. The root AGENTS.md asks for both to change together.

**Fix:** update the row with the result of this round.

## 5. Claims checked

- **They hold by Anthropic's documentation:** version `2026-10-21`, which refuses `temperature`; `Authorization: Bearer` with an API key; thinking on without a `thinking` field, and its text omitted, for both default models; 32,000 is below their limit of 128,000; cumulative counts in `message_delta`; `sent` as the sum of three fields; `cache_control` at the top of the request and not part of the prefix check.
- **They hold in the source:** every tool named in the table of texts exists; the new includes keep to `tests/layers_test.cpp`; `fail` copies `result`, so its usage must be set before; `refresh` compares documents while a review is open.
- **Not checked:** how Anthropic's server really behaves, including how often estimates arrive; whether 4.5 bytes per token is low for Claude. The number can't fall if it isn't. Of the pages on stop reasons and prompt caching I read only the first part.
