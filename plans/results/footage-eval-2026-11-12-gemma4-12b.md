# Footage evaluation: gemma4-12b (2026-11-12)

Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and `event.mp4` (four generated shots; a white square falls at 12.0 s), from `scripts/make_eval_fixtures.py`. Index built with the real analyzers (captions by `gemma4-12b`).

5 runs per case; pass bar: at least 4/5. Overall: **FAIL**.

| Case | Request | Passed | Median time | Median looks | Failure notes |
|---|---|---|---|---|---|
| F1 | Cut all the silences | 0/5 | 91 s | 0 | pause 2458-3958 still has 378 ms |
| F2 | Remove the ums and uhs | 0/5 | 8 s | 2 | filler 'Uh.' at 10963 still has 354 ms |
| F3 | Cut everything before I say 'okay so' | 5/5 | 4 s | 1 |  |
| F4 | Delete the shot where a white square falls | 4/5 | 42 s | 0 | shot 16000-24000 lost 8000 ms |
| F5 | Split the clip right when the white square starts falling | 0/5 | 300 s | 4 | no cut within 300 ms of 12000 (cuts at [8000, 15000, 16000]); no cut within 300 ms of 12000 (cuts at [8071]); timeout: the agent did not finish within 300 s |
| F6 | Add a title 'Intro' over the first shot | 5/5 | 7 s | 0 |  |

Indexing time per layer (seconds, CPU in the backend container):

- `talk.mp4`: silences 0.1, transcript 10.1, shots 0.6, captions 5.6
- `event.mp4`: silences 0.0, transcript 0.0, shots 0.7, captions 13.1
