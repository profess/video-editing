# Results: transitions, speed and time (plan 27)

[Plan](../27-transitions-and-time.md). Decisions: D-P27-1 (transitions), D-P27-2 (speed as points), D-P27-3 (its sound).

## Part 1: transitions (2027-01-01)

Steps 1a to 1c are built: all 17 types, in the window, for the agent and in the export.

**Tests:** all pass with the preset `app`, but `Window.DrawsNewPicturesWhilePlaying`, which is skipped because it needs a display. New: every type at its start and end and the points of the table in §4.4 (`drawing_test.cpp`), the layers of the scene, cases for `set_transition`, an export of a push compared with the preview, a transition whose file is missing, and the settings in the window.

**Playback.** Release build, a 4K file of 60 fps in a project of 30 fps, `--measure-cuts 12 --seconds 25`, pictures dropped of about 737:

| Transition | 2027-01-01, battery, Low Power Mode | 2027-01-02, mains power, first run | Second run | Limit |
|---|---|---|---|---|
| none | 0 | 81 (11 %) | 3 (0.4 %) | |
| `dissolve` | 0 | 33 (4.5 %) | 0 | 1 % |
| `whip` | 5 (0.7 %) | 9 (1.2 %) | 0 | 1 % |

Other builds ran at the same time (load 20 to 30). In the first run on mains power the clip without transitions was the worst, so the builds were the reason and not the transitions. Four or five cuts were played each time. `--measure-cuts` always makes a project of 30 fps, so nothing here says how a project of 60 fps plays.

**Evaluation.** `gemma4-12b` on NRP, only the affected cases:

| Case | Result |
|---|---|
| 26 "Put a whip pan between all clips" (new) | 4/5; the fifth ran out of time at 180 s |
| 10 crossfade, 13 background | 0/2 each, all out of time at 180 s, then 1/1 each in 11 and 12 s |

All five timeouts came from the first five runs, which were started together; every later run took 12 to 34 s. So the server was probably stuck, but this wasn't looked into.

**Where the code differs from the plan:** nothing that changes how it works. The choices made while building are at the end of the plan.

**Not done:** watching the transitions in the window at normal speed.

## Part 2: speed and time (2027-01-02)

Steps 2a to 2f are built: ramps, backwards, freeze, loops, forwards and back, and an exact length, in the window, for the agent and in the export, with their sound.

**Nobody has listened to the sound or watched a clip at normal speed.** The sound was only measured. Listen before this is called finished (§4.7a): speech, music and footsteps.

**Tests:** 288 of 289 pass with the preset `app`; `Window.DrawsNewPicturesWhilePlaying` is skipped, as it needs a display. New: `retime_test.cpp` (the tables of §4.9), `line_stretch_test.cpp` (§4.7a), and cases in the engine, preview, export, app, window, agent and timeline suites.

**Playing backwards (step 2b).** Release build, `editor --measure-backwards`, other builds running:

| File | Backwards, pictures late | Loop of 2 s | Limit |
|---|---|---|---|
| 1080p60, a key frame every 60 pictures | 0 % | 0 % | 1 % |
| 1080p60, a key frame every 250 | 0 % | 0 % | write down |
| 4K60 from a phone | 33 % and 43 % (two runs) | 0.3 % and 0.5 % | may show the nearest picture |

With the store of 40 pictures that the plan asked for, 1080p60 was 41 % late. Two changes brought it to 0: a larger store (about 500 MB, 40 to 128 pictures), and the next step back begins as soon as one is used. **At 4K60 backwards isn't smooth in the preview.** The export waits for each picture and is right.

**Found on the way:** after a jump back, pictures that lie far later counted as "the store is full", and the decoder waited. This was so before this plan, and made every loop late. `is_full_between` mends it.

**Sound, measured:**

| What | Result | In the plan |
|---|---|---|
| Length | right to the sample | the same |
| 440 Hz, 25 to 400 %, both directions | within 3 Hz, level within 2 % | the same |
| 100 % | the input | the same |
| Steps at the edges, turns and jumps (1000, 1005, 1007, 1010 ms; 25 to 300 %) | below 1.5 times the largest of the tone | the same |
| Place of a sound of 50 ms, 100 to 300 % | off by up to 9 ms | 4.5 ms |
| The same, 40 to 80 % | up to 23 ms for a tone that swells, 15 ms for one that begins at once, 13 ms for noise | 12 ms |
| Level of 20 s of speech backwards, at 50 and 200 % and in a ramp from 100 to 300 % | within 2 % of the file | "keeps its loudness" |
| Five such clips at once, 4K file | 2.6 % of the time they last | below 5 % |

The places are worse than the plan says. It is the rule itself: it prefers a place up to 10 ms away that continues the last grain. The trial used fewer sounds and places; this one had 5 kinds at 115 places. Nothing adds up over time. The test allows one frame at 60 fps (16.7 ms) for a tone that begins at once.

**Evaluation.** `gemma4-12b` on NRP, only these cases: 27 "Play the second clip backwards" 2/2, 28 "Freeze the last picture for 2 seconds" 2/2, and as a check on the changed prompt 15 "Blur the last 5 seconds" 2/2 and 17 "Mirror the second clip" 2/2. Case H2 (a slow moment) needs the real footage and wasn't run, though the prompt has a new line about it.

**Not done:** listening; a ramp on real footage in the window; case H2.
