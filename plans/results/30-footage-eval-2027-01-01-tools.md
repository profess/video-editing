# Footage evaluation: gemma4-12b (2027-01-01) (no vision)

Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and `event.mp4` (four generated shots; a white square falls at 12.0 s), from `evals/make_eval_fixtures.py`. Index built by the app's analyzers (captions by `gemma4-12b`).

1 runs per case; pass bar: at least 1/1. Overall: **FAIL**. Without vision, F4, F5, G4 are not gated (needs vision).

| Case | Request | Passed | Median time | Median looks | Failure notes |
|---|---|---|---|---|---|
| F1 | Cut all the silences | 1/1 | 11 s | 0 |  |
| F2 | Remove the ums and uhs | 1/1 | 10 s | 0 |  |
| F3 | Cut everything before I say 'okay so' | 1/1 | 18 s | 1 |  |
| F4 (not gated) | Delete the shot where a white square falls | 1/1 | 42 s | 0 |  |
| F5 (not gated) | Split the clip right when the white square starts falling | 0/1 | 34 s | 0 | no cut within 300 ms of 12000 (cuts at [8000]) |
| F6 | Add a title 'Intro' over the first shot | 1/1 | 8 s | 0 |  |
| F7 | Cut all the silences | 0/1 | 311 s | 0 | timeout: the agent did not finish within 300 s |
| L1 | Put the shot where a white square falls over the first 3 seconds | 0/1 | 40 s | 1 | main changed: [(0, 0, 28866)] |
| L2 | At the end, add the part where I say 'okay so' | 1/1 | 59 s | 2 |  |
| B1 | Tighten this up | 0/1 | 19 s | 0 | 21649 ms long |
| R1 | Delete the first 5 seconds | 1/1 | 185 s | 0 |  |
| R2 | Cut all the silences | 1/1 | 64 s | 0 |  |
| G1 | Cut all the silences | 1/1 | 54 s | 0 |  |
| G2 | Remove the ums and uhs | 1/1 | 20 s | 0 |  |
| G3 | Cut everything before I say 'Okay so, here is the secret that nobody ever told me about.' | 1/1 | 10 s | 1 |  |
| G4 (not gated) | Delete the part where a white square falls | 0/1 | 9 s | 0 | 5000 ms of the square are left |
| G5 | Keep only the part about cutting an interview | 0/1 | 43 s | 2 | 4638 of 595470 ms of the topic are left, and 0 ms of others |
| G6 | Delete the last sentence | 1/1 | 22 s | 1 |  |
| H1 | Make a 45-second edit of my clips to this song, cut on the beat, using the most intense moments. | 0/1 | 70 s | 4 | the song's track has sync_lock on |
| H3 | Zoom in on every impact. | 1/1 | 54 s | 0 |  |
| H4 | Flash white on the drop. | 1/1 | 29 s | 2 |  |
| H5 | Shake the screen on the crash. | 1/1 | 21 s | 0 |  |
| H6 | Add a big title 'HIGHLIGHTS' that fades in over the first second. | 1/1 | 16 s | 0 |  |
| H2 | Slow the moment around 0:12 to half speed. | 1/1 | 229 s | 0 |  |
| H7 | Music at 70 %, fade it out over the last 3 seconds, and mute the clip audio. | 1/1 | 230 s | 0 |  |

Issues left in 26 agent runs, per rule (plan 14 §4.3):

- none

Review rounds: 4.
Tokens per run, median: 52,977 sent (46,688 cached), 688 written.
Runs saved in `data/eval/runs/2027-01-01-222552/`.
