# Results: transitions, speed and time (plan 27)

[Plan](../27-transitions-and-time.md). Decisions: D-P27-1 (transitions).

## Part 1: transitions (2027-01-01)

Steps 1a to 1c are built: all 17 types, in the window, for the agent and in the export.

**Tests:** all pass with the preset `app`, but `Window.DrawsNewPicturesWhilePlaying`, which is skipped because it needs a display. New: every type at its start and end and the points of the table in §4.4 (`drawing_test.cpp`), the layers of the scene, cases for `set_transition`, an export of a push compared with the preview, a transition whose file is missing, and the settings in the window.

**Playback.** Release build, 4K at 60 fps, `--measure-cuts 12 --seconds 25`:

| Transition | Pictures dropped | Limit |
|---|---|---|
| none | 0 of 736 | |
| `dissolve` | 0 of 736 | 1 % |
| `whip` | 5 of 736 (0.7 %) | 1 % |

**This isn't a proof for 60 pictures a second:** the Mac ran on battery with Low Power Mode, and other builds ran at the same time. Only 736 pictures were due in 25 s, about 30 a second. Four cuts were played. Measure again on mains power.

**Evaluation.** `gemma4-12b` on NRP, only the affected cases:

| Case | Result |
|---|---|
| 26 "Put a whip pan between all clips" (new) | 4/5; the fifth ran out of time at 180 s |
| 10 crossfade, 13 background | 0/2 each, all out of time at 180 s, then 1/1 each in 11 and 12 s |

All five timeouts came from the first five runs, which were started together; every later run took 12 to 34 s. So the server was probably stuck, but this wasn't looked into.

**Where the code differs from the plan:** nothing that changes how it works. The choices made while building are at the end of the plan.

**Not done:** watching the transitions in the window at normal speed.
