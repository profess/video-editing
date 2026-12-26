# Footage evaluation: gemma4-12b (2026-12-26) (no vision), desktop app

Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and `event.mp4` (four generated shots; a white square falls at 12.0 s), from `scripts/make_eval_fixtures.py`. Index built with the real analyzers (captions by `gemma4-12b`).

5 runs per case; pass bar: at least 4/5. Overall: **FAIL**. Without vision, F4, F5, G4 are not gated (needs vision).

| Case | Request | Passed | Median time | Median looks | Failure notes |
|---|---|---|---|---|---|
| G5 | Keep only the part about cutting an interview | 2/5 | 116 s | 3 | 5211 of 595470 ms of the topic are left, and 0 ms of others; 800 of 595470 ms of the topic are left, and 0 ms of others |

Issues left in 5 agent runs, per rule (desktop plan 14 §4.3):

- none

Review rounds: 0.
Runs saved in `data/eval/runs/2026-12-26-120552/`.
