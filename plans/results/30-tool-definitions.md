# Why a model call has 15,000 tokens, and what the tools cost

2027-01-01, with `gemma4-12b` on NRP, after plan 30. Decisions: D-051 (the number in the window) and D-052 (the tool definitions).

## Where the tokens go

First call of "Trim the first 5 seconds off the video", on a project with three clips, counted by the server:

| Part | Tokens |
|---|---|
| Definitions of 46 tools | 11,203 |
| Rules of the prompt | 3,090 |
| Project, media and request | 1,011 |
| Whole request | 15,304 |

A run has at least two calls (the edit, then the reply), and each sends everything again. 92 % of it came from the cache in `eval_agent`, 83 % in `eval_footage`. `add_captions`, `set_text_style`, `set_clip_properties` and `set_effects` had 3,806 tokens.

## Optional fields never reached the model

Our schemas write an optional field as `anyOf: [T, null]`, and this is dropped before the model sees it. A test tool whose optional field had 2 or 42 allowed values had 59 tokens both times. Asked for the values, the model said "None are listed". Without `anyOf` it had 71 and 381 tokens, and the model listed them. Not tried with other models.

## After the change

| | Before | After |
|---|---|---|
| Whole request, tokens | 15,304 | 15,224 |
| Tool definitions, characters | 53,190 | 43,763 (-18 %) |

So the request is hardly smaller for this model: showing the types, limits and values costs about as much as describing the looks of texts once saves. A server that passes `anyOf` on should save more; not measured.

## Evaluation

[`eval_agent`](30-agent-eval-2027-01-01-tools.md): 42 of 50 runs passed. [`eval_footage`](30-footage-eval-2027-01-01-tools.md): 18 of 25 cases, one run each. Both were run before the last change of the prompt (below).

- **Case 1 (trim), 0/2, and one run of case 4:** out of time at the very start, when the server was slow. Case 1 then passed 3/3.
- **Case 9 ("Part 1", "Part 2"), 2/5, and F5, F7, L1, B1, G4, G5:** failed before too.
- **Case 11 (B-roll), 0/2, then 0/3:** the clip isn't muted. The old definitions gave 0/3 in the same hour, and 3/5 earlier that day. Unstable with both.
- **H1 (montage to a song) got worse, 0/4; the old definitions gave 3/3.** The model now saw `new_track` in `add_clip` and used it for the song, but it can't switch `sync_lock` off. The prompt now says to use `add_track` for music. With the final build: H1 3/3, case 12 (music) 3/3.

Not done: a full run with the final prompt, and anything with Claude.

All 225 tests of the preset `app` pass, except `DrawsNewPicturesWhilePlaying`, which needs a display and was skipped.
