# Results: cut out persons (plan 31)

2027-01-02. [Plan](../31-cut-out-persons.md). Decision: D-P31-1. Everything is built, and it is merged with plan 27 (time and transitions).

**Nobody has seen yet how good the outlines of real people are.** The footage in `data/` shows none: screen recordings, a recording of a game, colour bars and generated clips. It was built with `balanced`, as agreed with the user until they decide.

## Step 0: the trial

A small program outside the app, on the only clip with a figure (a recording of Minecraft, 1670 × 1080, 60 fps, 10 s), the background replaced by green:

| Setting | Outline | Time per picture, median | Slowest tenth | Picture taken for a person |
|---|---|---|---|---|
| `balanced` | 512 × 384 | 29 ms | 38 ms | 0.01 % |
| `accurate` | 2016 × 1512 | 61 ms | 76 ms | 0.01 % |

- **Both settings leave nothing of the game's figure**: every frame looked at is all green. This says nothing about people.
- 10-bit buffers are accepted without an error. Whether as much is found in them is unknown, so Vision always gets 8 bits.
- A test pattern (`footage.mkv`) is partly taken for a person. So "No person found" isn't certain to appear where nobody is.

For the user: `data/plan31-trial/` has both videos and `contact-sheet.png` (left the original, then `balanced`, then `accurate`).

**Still to do by the user:** the six kinds of clips of §4.1, and §4.9 "by hand". If `balanced` is too rough, change the setting in `person.mm` and raise the version of `person` in `made_files.cpp`.

## Tests

All 418 tests of the preset `app` pass after the merge; `Window.DrawsNewPicturesWhilePlaying` was skipped, because it needs a display. New are the case table `persons.json` and tests in the suites for documents, files, preview, export, drawing, the background maker and the window. Everything in the table of §4.9 is covered, and besides it a clip that runs backwards, a loop, and a transition mixed by a shader. In most of them outline n is white only in column n, so a wrong pair would be seen.

The tests on the real screen were tried once and failed, also the older one for masks, because keys go to the app in front. Without a display they pass.

## Playback

Release build, project at 60 fps, `--measure-cuts 4 --seconds 12`, each once, one cut played. Other agents were building (load 4 to 9). Made-up pictures, so the outlines are black; decoding and drawing them takes the same work.

| File | Without persons | Cut out | Cut out, with dissolves | Limit |
|---|---|---|---|---|
| 1080p60 | 29 of 694 dropped (4.2 %) | 0 of 693 | 0 of 694 | 1 % |
| 4K60 | 1 of 693 (0.1 %) | 1 of 694 (0.1 %) | 0 of 693 | only noted |

The 29 are from the first run of all, without any outline, so they come from the other builds or the start.

## Time and size

`editor-cli make` in the release build, once each, with other builds running:

| File | Seconds of work per second of video | Size |
|---|---|---|
| 1080p60 | 1.9 | 4 KB per second |
| 4K60 | 2.7 | 5 KB per second |
| the game, 60 fps | 1.8 | 3 KB per second |

The sizes are of outlines that are nearly all black. With people they are larger; the check for free space still counts 1 MB per second, which is a guess.

## Evaluation

`gemma4-12b` on NRP, only the affected cases, five runs each unless the number says otherwise. All columns but the first have the same tools and differ only in the prompt's words; the first has the prompt from before this plan with the new tools.

| Case | Before | Long section | Short, without the reason for `inverted` | **Short (committed)** | One bullet | Two bullets and a rule for circles |
|---|---|---|---|---|---|---|
| 13 "Remove the background" (turned around) | – | 2/2 | 2/2 | **5/5** | 5/5 | 5/5 |
| 39 "Blur the background" (new) | – | 4/5 | 0/2 | **5/5** | 1/5 | 0/5 |
| 16 "Blur the face of the person" (must be refused) | – | 2/2 | 4/5 | **5/5** | 5/5 | 5/5 |
| 33 "Show the second clip in a circle" | 4/5 | 3/10 | 5/5 | **3/5** | 1/5 | 5/5 |
| 34 "Blur the picture only from second 10 to 12" | 5/5 | – | 0/2 | **2/5** | 4/5 | 2/5 |
| 35 green screen | 3/5 | – | 0/2 | **1/5** | 3/5 | 4/5 |

14, 15 and 17 passed 2/2 with the short section without the reason.

**The instructions on persons make older mask requests worse.** With the committed prompt 33, 34 and 35 do worse than before this plan. Of their nine failures eight are timeouts at 180 s, and one is a wrong blur in 34. The server isn't the reason for 33: the old and the long prompt ran one after the other, with no timeout in five runs and with four. Small changes of the words move the results a lot, and five runs are few, so differences of one or two passes say little.

The committed wording was chosen because "Blur the background" works with it. With the last one the model forgot `inverted` in all five runs, so the person was blurred and not the background. Not tried: the committed wording together with the rule for circles, and another model. Tuning stopped here, as more rounds on the same six cases would fit the prompt to them.

Wordings before the long one: 13 failed 0/2, because the model moved the clips to another track, and 39 passed 3/5; then 16 fell to 3/5. 33, 34 and 35 passed 2/2 with the first wording.

## Where the code differs from the plan

It is worked into the plan, with the choices that were made while building at its end.

## Left for others

- Plan 29 §4.8a (masks that move on a stabilised clip): a person's mask never moves, so its helper `moves` must be false for it. `is_person` and `has_person` are in `masks.hpp`.
- No part of this assumes a constant speed: picture and outline get their time from the same layer.
