# Agent evaluation: gemma4-12b (2026-11-12)

5 runs per case; pass bar: at least 4/5. Overall: **PASS**.

| # | Request | Passed | Median time | Failure notes |
|---|---|---|---|---|
| 1 | Trim the first 5 seconds off the video | 5/5 | 29 s |  |
| 2 | Delete the second clip and close the gap | 5/5 | 5 s |  |
| 3 | Split the clip at 0:12 | 5/5 | 5 s |  |
| 4 | Move the last clip to the beginning | 5/5 | 6 s |  |
| 5 | Add a title that says 'Intro' for the first 3 seconds | 5/5 | 3 s |  |
| 6 | Change the title text to 'Welcome' | 5/5 | 4 s |  |
| 7 | Make the whole video 30 seconds long by cutting from the end | 5/5 | 14 s |  |
| 8 | Remove everything between 0:10 and 0:20 | 5/5 | 4 s |  |
| 9 | Add captions 'Part 1' and 'Part 2' at the start of each clip | 4/5 | 129 s | timeout: the agent did not finish within 180 s |
| 10 | Add a crossfade | 5/5 | 6 s |  |
