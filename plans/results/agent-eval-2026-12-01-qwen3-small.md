# Agent evaluation: qwen3-small (2026-12-01)

5 runs per case; pass bar: at least 4/5. Overall: **PASS**.

| # | Request | Passed | Median time | Failure notes |
|---|---|---|---|---|
| 1 | Trim the first 5 seconds off the video | 5/5 | 29 s |  |
| 2 | Delete the second clip and close the gap | 5/5 | 10 s |  |
| 3 | Split the clip at 0:12 | 5/5 | 106 s |  |
| 4 | Move the last clip to the beginning | 5/5 | 12 s |  |
| 5 | Add a title that says 'Intro' for the first 3 seconds | 5/5 | 14 s |  |
| 6 | Change the title text to 'Welcome' | 5/5 | 10 s |  |
| 7 | Make the whole video 30 seconds long by cutting from the end | 5/5 | 18 s |  |
| 8 | Remove everything between 0:10 and 0:20 | 5/5 | 28 s |  |
| 9 | Add captions 'Part 1' and 'Part 2' at the start of each clip | 5/5 | 86 s |  |
| 10 | Add a crossfade | 5/5 | 13 s |  |
