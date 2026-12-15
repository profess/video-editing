# Agent evaluation: gemma4-12b (2026-12-07)

5 runs per case; pass bar: at least 4/5. Overall: **FAIL**.

| # | Request | Passed | Median time | Failure notes |
|---|---|---|---|---|
| 1 | Trim the first 5 seconds off the video | 5/5 | 137 s |  |
| 2 | Delete the second clip and close the gap | 5/5 | 8 s |  |
| 3 | Split the clip at 0:12 | 5/5 | 10 s |  |
| 4 | Move the last clip to the beginning | 5/5 | 13 s |  |
| 5 | Add a title that says 'Intro' for the first 3 seconds | 5/5 | 10 s |  |
| 6 | Change the title text to 'Welcome' | 5/5 | 6 s |  |
| 7 | Make the whole video 30 seconds long by cutting from the end | 5/5 | 34 s |  |
| 8 | Remove everything between 0:10 and 0:20 | 5/5 | 11 s |  |
| 9 | Add captions 'Part 1' and 'Part 2' at the start of each clip | 2/5 | 180 s | timeout: the agent did not finish within 180 s |
| 10 | Add a crossfade | 5/5 | 16 s |  |
| 11 | Put B-roll over 0:05–0:10 | 0/5 | 58 s | expected muted upper B-roll and unchanged Main; timeout: the agent did not finish within 180 s |
| 12 | Add music underneath | 4/5 | 25 s | expected a full music bed at zero on a non-sync-locked track |
