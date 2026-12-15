# Agent evaluation: gemma4-12b (2026-12-07) — baseline (prompt before plan 11 D4 change)

5 runs per case; pass bar: at least 4/5. Overall: **FAIL**.

| # | Request | Passed | Median time | Failure notes |
|---|---|---|---|---|
| 1 | Trim the first 5 seconds off the video | 5/5 | 44 s |  |
| 2 | Delete the second clip and close the gap | 5/5 | 9 s |  |
| 3 | Split the clip at 0:12 | 5/5 | 11 s |  |
| 4 | Move the last clip to the beginning | 5/5 | 11 s |  |
| 5 | Add a title that says 'Intro' for the first 3 seconds | 5/5 | 11 s |  |
| 6 | Change the title text to 'Welcome' | 5/5 | 6 s |  |
| 7 | Make the whole video 30 seconds long by cutting from the end | 5/5 | 27 s |  |
| 8 | Remove everything between 0:10 and 0:20 | 5/5 | 13 s |  |
| 9 | Add captions 'Part 1' and 'Part 2' at the start of each clip | 2/5 | 180 s | timeout: the agent did not finish within 180 s |
| 10 | Add a crossfade | 5/5 | 15 s |  |
| 11 | Put B-roll over 0:05–0:10 | 0/5 | 85 s | expected muted upper B-roll and unchanged Main |
| 12 | Add music underneath | 4/5 | 19 s | expected a full music bed at zero on a non-sync-locked track |
