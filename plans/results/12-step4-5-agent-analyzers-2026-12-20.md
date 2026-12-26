# Plan 12, steps 4 and 5: agent and analyzers in C++ (2026-12-20)

The Python backend is the reference. Unless noted, each check compares the C++ version with it.

**Not run yet:** the evaluation with the real model (bar: 4 of 5 demo chains). The checks below show that the model gets the same text and that its edits work, not how well it does with them.

## Agent

| Check | Result |
|---|---|
| Tool definitions, perception answers, footage logs, revise prompts, whole scripted runs | 118 of 118 tests pass; every request is byte for byte the same |
| Random projects and footage, perception answers and logs | 18000 of 18000 identical |
| HTTP client against a local server (retries, limits, timeouts, no token in errors) | 8 of 8 tests pass |
| Demo chain C1 to C3 through `eval_footage.py --demo --desktop`, with a **scripted** model | 3 of 3 chains pass |

In the last check the model was a script that answers with fixed tool calls. It covers the command, the C++ footage index, the tools and the edits together.

## Analyzers

| Check | Result |
|---|---|
| Rules for silences, shots, words and captions; three media files | 16 of 16 tests pass |
| Silences and shots on 34 generated files | identical, except one time that is 1 ms off, and shots in `.ts` files (about 23 ms, on purpose: D-007) |
| 181 frames | the same pixels |
| Transcript of the demo talk (29 s) | the same 70 words as faster-whisper, all 4 fillers kept; most times within 20 ms, at most 120 ms apart |
| Time to recognize it | about 2 s, against 55 s for faster-whisper on the CPU |
| 98 s recording with 70 s of near silence | no invented words |

The talk is synthetic speech, so real recordings may show larger differences.

## Everything else

- All 370 C++ tests pass, also in a build with address and undefined-behaviour checks. clang-tidy reports nothing for the new files.
- The backend's 387 unit tests pass. Its integration tests were not run.
- FFmpeg reports the license "LGPL version 2.1 or later".

## A bug found in the reference

A word that began just before a clip got a negative time on the timeline (for example -54 ms). `remove_ranges` rejects negative times, so removing such a filler failed. Both versions now limit words to their clip (DECISIONS 066).
