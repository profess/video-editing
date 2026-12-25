# Plan 17: the desktop tests on GitHub Actions, 2026-12-25

[Pull request 4](https://github.com/profess/video-editing/pull/4), runner `macos-26` (3 cores, virtual).

| Run | Time | Result |
|---|---|---|
| 1, nothing cached | 11 min | 1 of 526 failed: `Preview.PlaysWithTheSoundAsItsClock` |
| 2, libraries cached, measuring | 6 min | the same |
| 3, libraries and Qt cached | 3.5 min | all passed |
| 4, one expected value wrong on purpose | – | red: `Snapping.MatchesTheWebApp` as intended, and by chance `Frames.ComeFromTheRightTime` |

| Step | Nothing cached | All cached |
|---|---|---|
| Get vcpkg | 12 s | 10 s |
| Get Qt | 28 s | 9 s |
| Configure, with the libraries | 377 s | 14 s |
| Build | 183 s | 124 s |
| Test | 53 s | 39 s |

- **Nothing is excluded.** The runner draws with Metal, encodes and decodes video, and has a virtual sound device. `Window.DrawsNewPicturesWhilePlaying` is skipped, as on our machines without a display.
- **Two tests were wrong, not the app.** `Preview.PlaysWithTheSoundAsItsClock` wanted 40 different pictures in 1.5 s, but its pauses of 8 ms took about 45 ms on the runner, so it looked only 32 to 42 times. It failed when it ran alone too, so the load wasn't the cause, and the sound clock ran smoothly. It now compares with the pictures that were due when it looked.
- `Frames.ComeFromTheRightTime` and `Frames.AreUpright` wrote to the same temporary file, so they could break each other when they ran at the same time (`ctest -j3`). Each process now has its own file.
- Both caches together take 377 MB of the 10 GB.
