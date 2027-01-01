# Measurements for plan 30 (agent progress), 2027-01-01

Model `gemma4-12b` on NRP, `build/app/editor-cli` of that day with uncommitted work. The 22 requests of `evals/eval_agent.py`, 2 runs each, through a small local proxy that wrote down every model call. Once with today's prompt, once with one more rule that asks for a short sentence for the user before each tool call. Both at the same time, 4 runs in parallel each. Nothing here was measured with Claude.

| | Today's prompt | With the rule |
|---|---|---|
| Model calls answered | 91 | 104 |
| Answers with tool calls | 49 | 62 |
| … that also had text for the user | **0** | **18** |
| Time of a call, median / longest | 8.8 / 115 s | 7.2 / 103 s |
| Time of a run's first call, median | 16.5 s | 13.3 s |
| Calls that took over 90 s (the client gives up then) | 5 | 6 |
| Tokens sent per call, median | 15,788 | 15,869 |
| Tokens written per call, median | 93 | 150 |
| All tokens per run, mean | 33,000 | 39,000 |
| Cases passed | 40 of 44 | 40 of 44 |
| Bytes of the request per token sent, lowest / median / highest | 4.08 / 4.39 / 4.43 | 4.03 / 4.38 / 4.43 |

What follows:

- **The model says nothing by itself.** And of the 18 texts, 5 were long thoughts or had ids in them. A filter "first line, at most 120 characters, none of `_`, `` ` ``, `{`" lets 13 through. Of these, 5 begin with "The user wants to …": dull, but harmless.
- **Nearly all tokens are sent, not written** (99 %), and the server had 87 % of the sent ones in its cache.
- **The size of the request divided by 4.5 is always a little too low** (at most 98.5 % of the real count), so a number that starts with it never has to go back.
- The rule did no visible harm, but 2 runs per case can't show a small one. The failed cases differ a little: both failed "Part 1/Part 2" twice (out of time). Today's prompt failed the B-roll twice, the rule the B-roll once and the music once.
- No run was seen to end early because the sentence came without its tool call.

## A streamed answer

One made-up request (two ranges to cut, one tool), asked once whole and once streamed:

- Both took 5.7 s. The first chunk came after 1.0 s.
- Of 167 chunks, 148 were thinking (`delta.reasoning`), 13 text and 3 the tool call. So for most of the time there is nothing but thinking.
- Order: thinking, text, the tool's name, its arguments.
- With `stream_options: {"include_usage": true}` the last chunk before `[DONE]` has `choices: []` and `usage` with `prompt_tokens`, `completion_tokens` and `prompt_tokens_details.cached_tokens`. The counts were those of the whole answer.

## What Anthropic's documentation says

[OpenAI SDK compatibility](https://platform.claude.com/docs/en/cli-sdks-libraries/libraries/openai-sdk), read on 2027-01-01, not tried:

- `stream` and `stream_options` are "fully supported", and so are `prompt_tokens` and `completion_tokens`.
- `prompt_tokens_details` is "always empty": no count of cached tokens. Prompt caching isn't supported at all there; it needs Anthropic's own API.
- "The response doesn't include Claude's thinking." While Claude thinks, nothing is documented to arrive.
- Anthropic's own API can send `estimated_tokens` during thinking, with the beta header `thinking-token-count-2026-05-13` ([thinking blocks](https://platform.claude.com/docs/en/build-with-claude/thinking/reference/blocks)). The page on the OpenAI-compatible address doesn't mention it.
