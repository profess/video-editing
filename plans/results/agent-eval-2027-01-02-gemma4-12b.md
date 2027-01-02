# Agent evaluation: gemma4-12b (2027-01-02)

2 runs per case, 5 if they disagree; then the bar is 4 of 5. Overall: **FAIL**.

| # | Request | Passed | Median time | Failure notes |
|---|---|---|---|---|
| 1 | Trim the first 5 seconds off the video | 2/2 | 72 s |  |
| 2 | Delete the second clip and close the gap | 2/2 | 28 s |  |
| 3 | Split the clip at 0:12 | 2/2 | 28 s |  |
| 4 | Move the last clip to the beginning | 2/2 | 11 s |  |
| 5 | Add a title that says 'Intro' for the first 3 seconds | 2/2 | 14 s |  |
| 6 | Change the title text to 'Welcome' | 2/2 | 13 s |  |
| 7 | Make the whole video 30 seconds long by cutting from the end | 2/2 | 14 s |  |
| 8 | Remove everything between 0:10 and 0:20 | 2/2 | 11 s |  |
| 9 | Add captions 'Part 1' and 'Part 2' at the start of each clip | 0/2 | 180 s | timeout: the agent did not finish within 180 s |
| 10 | Add a crossfade | 2/2 | 23 s |  |
| 11 | Put B-roll over 0:05–0:10 | 0/2 | 63 s | expected muted upper B-roll and unchanged Main |
| 12 | Add music underneath | 2/2 | 35 s |  |
| 13 | Remove the background | 2/2 | 12 s |  |
| 14 | Give the whole video a vignette and some film grain | 2/2 | 12 s |  |
| 15 | Blur the last 5 seconds | 2/2 | 53 s |  |
| 16 | Blur the face of the person | 2/2 | 30 s |  |
| 17 | Mirror the second clip | 2/2 | 9 s |  |
| 18 | The cut between the first and the second clip comes half a second too early, but keep the length | 2/2 | 24 s |  |
| 19 | Repeat the first clip at the end | 2/2 | 17 s |  |
| 20 | Add captions | 2/2 | 6 s |  |
| 21 | Cut the silences and add captions with three words at a time | 2/2 | 27 s |  |
| 22 | Make the title yellow with a black outline | 2/2 | 26 s |  |
| 23 | Put the logo in the top right corner for the whole video | 2/2 | 64 s |  |
| 24 | Add a red progress bar at the bottom | 2/2 | 23 s |  |
| 25 | Make a slideshow of the photos, 3 seconds each | 2/2 | 67 s |  |
| 26 | Make this a vertical video for TikTok | 2/2 | 19 s |  |
| 27 | Crop this to 9:16 | 2/2 | 16 s |  |
| 28 | The clips are not equally loud, fix that | 2/2 | 23 s |  |
| 29 | Make the music quieter while someone speaks | 2/2 | 22 s |  |
| 30 | Remove the background noise | 2/2 | 9 s |  |
| 31 | The first clip is shaky, fix that | 2/2 | 13 s |  |
| 32 | One can hardly hear the speaker over the wind | 2/2 | 31 s |  |
| 33 | Show the second clip in a circle | 1/5 | 180 s | timeout: the agent did not finish within 180 s |
| 34 | Blur the picture only from second 10 to 12 | 2/2 | 86 s |  |
| 35 | The second clip was filmed in front of a green screen. Put a plain white background behind it | 2/5 | 154 s | the video was changed; timeout: the agent did not finish within 180 s |
| 36 | Put a whip pan between all clips | 2/2 | 25 s |  |
| 37 | Play the second clip backwards | 2/2 | 18 s |  |
| 38 | Freeze the last picture for 2 seconds | 4/5 | 51 s | video [(0, 15000, 'a1', 0), (15000, 35000, 'a2', 0), (35000, 49000, 'a3', 0)], 49000 ms |
| 39 | Make this vertical, and keep the speaker in the picture | 2/2 | 18 s |  |
| 40 | Blur the background | 2/2 | 23 s |  |

Issues left in 89 agent runs, per rule (plan 14 §4.3):

- none

Review rounds: 0.
Tokens per run, median: 47,465 sent (47,232 cached), 460 written.
Runs saved in `data/eval/runs/2027-01-02-154519/`.

## Notes

This ran on all of plans 24 to 31 together (`ae2a36a`).

- **33 (circle) and 35 (green screen)** mostly ran out of time while the model worked out the width of the circle or the track of the background. The prompt now says both. After that 33, 34, 35, 13 and 40 were run again: 2/2 each. The other cases were not run again with these two sentences.
- **9 (given captions) and 11 (B-roll)** were weak before these plans too: 3/5 and 1/5 in the [evaluation of 2026-12-26](agent-eval-2026-12-26-gemma4-12b-desktop.md). In 11 the clip is at the right place, but the agent doesn't mute it. Not solved.
