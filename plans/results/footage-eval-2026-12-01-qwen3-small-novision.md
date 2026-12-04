# Footage evaluation: qwen3-small (2026-12-01) (no vision)

Fixtures: synthetic `talk.mp4` (macOS `say` speech with known pauses and fillers) and `event.mp4` (four generated shots; a white square falls at 12.0 s), from `scripts/make_eval_fixtures.py`. Index built with the real analyzers (captions by `gemma4-12b`).

5 runs per case; pass bar: at least 4/5. Overall: **PASS**. Without vision, F4, F5 are not gated (needs vision).

| Case | Request | Passed | Median time | Median looks | Failure notes |
|---|---|---|---|---|---|
| F1 | Cut all the silences | 5/5 | 24 s | 0 |  |
| F2 | Remove the ums and uhs | 5/5 | 16 s | 1 |  |
| F3 | Cut everything before I say 'okay so' | 5/5 | 19 s | 1 |  |
| F4 (not gated) | Delete the shot where a white square falls | 5/5 | 23 s | 0 |  |
| F5 (not gated) | Split the clip right when the white square starts falling | 0/5 | 52 s | 0 | no cut within 300 ms of 12000 (cuts at [8000]) |
| F6 | Add a title 'Intro' over the first shot | 5/5 | 18 s | 0 |  |

Indexing time per layer (seconds, CPU in the backend container):

- `talk.mp4`: silences 0.1, transcript 50.7, shots 1.4, captions 9.8
- `event.mp4`: silences 0.0, transcript 0.0, shots 1.7, captions 26.0
