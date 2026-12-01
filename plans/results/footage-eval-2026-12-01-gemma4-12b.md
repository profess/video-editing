# Footage evaluation: gemma4-12b (2026-12-01)

Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and `event.mp4` (four generated shots; a white square falls at 12.0 s), from `scripts/make_eval_fixtures.py`. Index built with the real analyzers (captions by `gemma4-12b`).

5 runs per case; pass bar: at least 4/5. Overall: **FAIL**.

| Case | Request | Passed | Median time | Median looks | Failure notes |
|---|---|---|---|---|---|
| F1 | Cut all the silences | 5/5 | 9 s | 1 |  |
| F2 | Remove the ums and uhs | 5/5 | 7 s | 1 |  |
| F3 | Cut everything before I say 'okay so' | 5/5 | 6 s | 1 |  |
| F4 | Delete the shot where a white square falls | 5/5 | 55 s | 1 |  |
| F5 | Split the clip right when the white square starts falling | 0/5 | 300 s | 1 | llm_error: APITimeoutError: Request timed out.; no cut within 300 ms of 12000 (cuts at [8000]); timeout: the agent did not finish within 300 s |
| F6 | Add a title 'Intro' over the first shot | 5/5 | 9 s | 0 |  |

Indexing time per layer (seconds, CPU in the backend container):

- `talk.mp4`: silences 0.1, transcript 50.7, shots 1.4, captions 9.8
- `event.mp4`: silences 0.0, transcript 0.0, shots 1.7, captions 26.0
