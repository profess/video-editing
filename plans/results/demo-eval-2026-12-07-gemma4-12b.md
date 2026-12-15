# Demo-chain evaluation: gemma4-12b (2026-12-07)

Plan 11 §4.2. Fixtures: synthetic `talk.mp4` on the main track at 0 and `broll.mp4` (a copy of `event.mp4`) in the library, 1920x1080 at 60 fps, vision off. Each step runs the real agent on the previous step's result; a failed step ends the chain.

5 runs; bar: at least 4/5 full chains. Full chains passed: **5/5**, overall **PASS**.

| Step | Mode | Prompt | Passed | Ran | Median time |
|---|---|---|---|---|---|
| C1 | Plan | Cut all the silences and the ums and uhs | 5/5 | 5 | 42 s |
| C2 | Normal | Put the B-roll over the part where I say the second trick is to start with your best line | 5/5 | 5 | 73 s |
| C3 | Normal | Add a title 'Three editing tricks' for the first 3 seconds | 5/5 | 5 | 11 s |

First failure per failed run:

- none

## Attempts under D4 (plan 11 §4.2)

The demo wording never changed. Only `backend/app/agent/prompts/system_v2.md` changed (one rule added under "Seeing the footage"). Each run used the same command, `--demo --runs 5`.

| Attempt | Prompt change | Full chains | C1 | C2 | C3 | Typical C2 failure |
|---|---|---|---|---|---|---|
| 0 (baseline) | none | 0/5 | 5/5 | 0/5 | 0/0 ran | B-roll starts at the `find_in_transcript` match ("the second trick…", 11 321 ms) and not at the SAID line's start ("Okay, so, …", 10 365 ms): 2340 of 3506 ms covered. Twice it also ran the full 30 s B-roll past the line. |
| 1 | "To put a clip (e.g. B-roll) over "the part where I say ...", cover the whole SAID line that contains the words, from that line's start to its end, not only the matched words. Place it with timeline_start_ms = the line's start and source_out_ms = source_in_ms + (line end - line start), so it ends with the line." | 2/5 | 5/5 | 2/5 | 2/2 | still started at the match (3 runs) |
| 2 (kept) | Attempt 1, plus: find_in_transcript gives the matched words; look up the SAID line around them in the footage log (or get_transcript); "The line often starts before the matched words: start at the line's start, not at the match's start_ms." | **5/5** | 5/5 | 5/5 | 5/5 | none |

The table at the top of this file is attempt 2's report.

## Existing evaluations with the kept change (D4)

Both full evaluations were re-run with attempt 2's prompt. They were also re-run with the prompt as it was before (the original `system_v2.md` bind-mounted over the changed file), to tell regressions apart from failures that already existed. Neither had been run since plan 09 and A5 changed the prompt and the cases.

| Evaluation | With the change | Baseline (before) | Below bar in both |
|---|---|---|---|
| `eval_agent.py` | FAIL: [agent-eval-2026-12-07-gemma4-12b.md](agent-eval-2026-12-07-gemma4-12b.md) | FAIL: [agent-eval-2026-12-07-gemma4-12b-baseline.md](agent-eval-2026-12-07-gemma4-12b-baseline.md) | case 9 captions 2/5 in both (180 s timeouts); case 11 "Put B-roll over 0:05–0:10" 0/5 in both (B-roll placed correctly, track not muted) |
| `eval_footage.py` (no vision) | FAIL: [footage-eval-2026-12-07-gemma4-12b-novision.md](footage-eval-2026-12-07-gemma4-12b-novision.md) | FAIL: [footage-eval-2026-12-07-gemma4-12b-novision-baseline.md](footage-eval-2026-12-07-gemma4-12b-novision-baseline.md) | F7 (Plan-mode revise) 0/5 in both; F5 0/5 in both, but F5 is not gated without vision |

All other gated cases pass 4/5 or 5/5 in both runs. The change caused no regression. Case 11 checks the B-roll *track* mute rule, not the new rule. The failures above already existed with `gemma4-12b` and are open outside plan 11.
