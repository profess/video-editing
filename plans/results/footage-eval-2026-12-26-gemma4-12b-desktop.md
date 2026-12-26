# Footage evaluation: gemma4-12b (2026-12-26), desktop app

Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and `event.mp4` (four generated shots; a white square falls at 12.0 s), from `scripts/make_eval_fixtures.py`. Index built with the real analyzers (captions by `gemma4-12b`).

5 runs per case; pass bar: at least 4/5. Overall: **FAIL**.

| Case | Request | Passed | Median time | Median looks | Failure notes |
|---|---|---|---|---|---|
| F1 | Cut all the silences | 5/5 | 12 s | 0 |  |
| F2 | Remove the ums and uhs | 5/5 | 8 s | 0 |  |
| F3 | Cut everything before I say 'okay so' | 5/5 | 22 s | 1 |  |
| F4 | Delete the shot where a white square falls | 5/5 | 25 s | 0 |  |
| F5 | Split the clip right when the white square starts falling | 0/5 | 192 s | 1 | no cut within 300 ms of 12000 (cuts at [8000]); timeout: the agent did not finish within 300 s |
| F6 | Add a title 'Intro' over the first shot | 5/5 | 11 s | 0 |  |
| F7 | Cut all the silences | 0/5 | 310 s | 0 | revision: kept only 846 ms of the 1400 ms pause before 'okay so'; timeout: the agent did not finish within 300 s |
| L1 | Put the shot where a white square falls over the first 3 seconds | 0/5 | 47 s | 1 | main changed: [(0, 0, 28866)] |
| L2 | At the end, add the part where I say 'okay so' | 5/5 | 31 s | 2 |  |
| B1 | Tighten this up | 1/5 | 43 s | 0 | 21649 ms long; 22049 ms long |
| R1 | Delete the first 5 seconds | 4/5 | 213 s | 0 | Clip talk1 starts inside the word "we're" (source 5000 ms; the word is at 4760-5120 ms). Reply: "I've removed the first 5 seconds from the beginning of your video." |
| R2 | Cut all the silences | 5/5 | 64 s | 0 |  |

Issues left in 65 agent runs, per rule (desktop plan 14 §4.3):

- `cut_in_word`: 5

Review rounds: 12.
Runs saved in `data/eval/runs/2026-12-26-121019/`.
