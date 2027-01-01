# Agent evaluation: gemma4-12b (2027-01-01)

2 runs per case, 5 if they disagree; then the bar is 4 of 5. Overall: **FAIL**.

| # | Request | Passed | Median time | Failure notes |
|---|---|---|---|---|
| 1 | Trim the first 5 seconds off the video | 0/2 | 184 s | timeout: the agent did not finish within 180 s |
| 2 | Delete the second clip and close the gap | 2/2 | 101 s |  |
| 3 | Split the clip at 0:12 | 2/2 | 104 s |  |
| 4 | Move the last clip to the beginning | 4/5 | 10 s | timeout: the agent did not finish within 180 s |
| 5 | Add a title that says 'Intro' for the first 3 seconds | 2/2 | 12 s |  |
| 6 | Change the title text to 'Welcome' | 2/2 | 145 s |  |
| 7 | Make the whole video 30 seconds long by cutting from the end | 2/2 | 23 s |  |
| 8 | Remove everything between 0:10 and 0:20 | 2/2 | 16 s |  |
| 9 | Add captions 'Part 1' and 'Part 2' at the start of each clip | 2/5 | 180 s | timeout: the agent did not finish within 180 s |
| 10 | Add a crossfade | 2/2 | 22 s |  |
| 11 | Put B-roll over 0:05–0:10 | 0/2 | 86 s | expected muted upper B-roll and unchanged Main |
| 12 | Add music underneath | 2/2 | 41 s |  |
| 13 | Remove the background | 2/2 | 14 s |  |
| 14 | Give the whole video a vignette and some film grain | 2/2 | 10 s |  |
| 15 | Blur the last 5 seconds | 2/2 | 15 s |  |
| 16 | Blur the face of the person | 2/2 | 6 s |  |
| 17 | Mirror the second clip | 2/2 | 13 s |  |
| 18 | The cut between the first and the second clip comes half a second too early, but keep the length | 2/2 | 21 s |  |
| 19 | Repeat the first clip at the end | 2/2 | 29 s |  |
| 20 | Add captions | 2/2 | 18 s |  |
| 21 | Cut the silences and add captions with three words at a time | 2/2 | 12 s |  |
| 22 | Make the title yellow with a black outline | 2/2 | 21 s |  |

Issues left in 50 agent runs, per rule (plan 14 §4.3):

- none

Review rounds: 0.
Tokens per run, median: 30,944 sent (30,368 cached), 292 written.
Runs saved in `data/eval/runs/2027-01-01-221608/`.
