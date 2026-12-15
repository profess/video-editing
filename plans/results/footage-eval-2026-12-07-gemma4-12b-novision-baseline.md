# Footage evaluation: gemma4-12b (2026-12-07) (no vision) — baseline (prompt before plan 11 D4 change)

Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and `event.mp4` (four generated shots; a white square falls at 12.0 s), from `scripts/make_eval_fixtures.py`. Index built with the real analyzers (captions by `gemma4-12b`).

5 runs per case; pass bar: at least 4/5. Overall: **FAIL**. Without vision, F4, F5 are not gated (needs vision).

| Case | Request | Passed | Median time | Median looks | Failure notes |
|---|---|---|---|---|---|
| F1 | Cut all the silences | 5/5 | 17 s | 1 |  |
| F2 | Remove the ums and uhs | 5/5 | 10 s | 1 |  |
| F3 | Cut everything before I say 'okay so' | 5/5 | 14 s | 1 |  |
| F4 (not gated) | Delete the shot where a white square falls | 5/5 | 50 s | 0 |  |
| F5 (not gated) | Split the clip right when the white square starts falling | 0/5 | 114 s | 0 | no cut within 300 ms of 12000 (cuts at [16000]); no cut within 300 ms of 12000 (cuts at [8000]) |
| F6 | Add a title 'Intro' over the first shot | 5/5 | 11 s | 0 |  |
| F7 | Cut all the silences | 0/5 | 234 s | 1 | revision: kept only 846 ms of the 1400 ms pause before 'okay so'; revision: lost 333 ms of speech: 'Um.'; timeout: the agent did not finish within 300 s |

Indexing time per layer (seconds, CPU in the backend container):

- `talk.mp4`: silences 0.1, transcript 55.1, shots 2.1, captions 99.7
- `event.mp4`: silences 0.0, transcript 0.0, shots 1.2, captions 14.3
