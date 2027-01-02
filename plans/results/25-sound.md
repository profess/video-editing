# Plan 25: sound, results (2027-01-02)

All steps of [plan 25](../25-sound.md) are built. **Not done: listening.** Nobody has heard it yet; see the end.

## Tests

`ctest --preset app`: 280 of 280 pass. New: `tests/sound_test.cpp` (22 tests), 17 operation cases, and tests in the agent, operations, timeline, export, app and window suites. All expected values of §4.9 are met as the plan gives them.

The export of two sounds with track and master volume is within 1.5 LU of `mix_loudness`.

## Starting to play

Time to make a `Mixer` and get its first 50 ms of sound, release build, median (worst) of 15 places in a real video. Other builds were running on the Mac at the time (load 10), so the numbers are rather too high.

| Project | Time | More than without |
|---|---|---|
| five clips at once, no effects | 28 ms (28) | |
| the same with `echo` at 1000 ms, `reduce_noise`, `compress`, `pitch`, `room` | 42 ms (43) | 14 ms |
| five clips, a row of clips of 80 ms, and music that doesn't duck | 44 ms (46) | |
| the same, and the music ducks | 52 ms (55) | 8 ms |
| effects and ducking together | 84 ms (97) | 40 ms |

The limit was 50 ms more for each. It was measured at the mixer, not in the window: what comes after it didn't change.

## The agent

`gemma4-12b`, two runs each, only the new cases and one that the new text could disturb. No full run.

| # | Request | Passed |
|---|---|---|
| 12 | Add music underneath | 2/2 |
| 26 | The clips are not equally loud, fix that | 2/2 |
| 27 | Make the music quieter while someone speaks | 2/2 |
| 28 | Remove the background noise | 2/2 |

## Still to do by ear

- a word cut off right behind a slow clip
- each effect at its usual value on real speech
- ducking on a talking video with a song
- slow and fast speech
