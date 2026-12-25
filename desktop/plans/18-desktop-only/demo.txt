# Demo runbook

For the presenter. About three minutes: one project, edited by the agent and by hand, with the agent's work visible, reviewable and undoable. `tests/demo_run.cpp` runs the steps S1 to S7 automatically.

## Before the day

1. **Record the talk:** 1–2 minutes, 1080p, a talking head with natural pauses, at least two "um"s, and one clearly worded phrase to place the B-roll on (the synthetic example says "Okay so, the second trick is to start with your best line"). **Pick a B-roll clip** and name the file `broll.mp4`, so "the B-roll" matches it by name.
2. **Get the app:** build the preset `app-release` ([AGENTS.md](AGENTS.md#build-and-test)) and open it.
3. **Settings:** enter the API key and press **Test**. In the library, download the speech model (490 MB, once).
4. **Set up the project:** **New project**, 1920 × 1080, 60 frames per second. Add both files. Wait until both say "Indexed"; that takes minutes. Put the talk at the start of the main track.
5. **Rehearse the script twice** and **record a backup screen capture** of a good run.
6. **Reset to S1 after each rehearsal:** press Undo until the timeline shows only the talk. Don't undo past that: placing the talk is a step too. Empty tracks may stay behind; that is fine.

## On the day, 30 minutes before

1. Open the project. The library must show both files as "Indexed", and none as "Missing".
2. **Settings**, **Test**: it must say that it works.
3. Close other heavy apps.

## The script

Type the prompts exactly as written. In S4, use your own phrase in place of the example.

| Step | Do | Say |
|---|---|---|
| S1 | Show the open project: the talk on the main track, both files "Indexed" in the library. | "An ordinary editor: library, preview, multi-track timeline. Both clips were indexed when I added them: transcript, silences, shots." |
| S2 | **Agent** tab, switch to **Plan**, type `Cut all the silences and the ums and uhs`, **Propose**. Show the list of changes, switch to **Proposed**, scrub across a cut, switch to **Current**, then **Apply**. | "In Plan mode the agent proposes and I review before anything is saved. It used the transcript to find the pauses and fillers. The timeline is visibly shorter." |
| S3 | **Undo agent edit**, then **Redo**. | "Everything the agent did is one undo step." |
| S4 | Switch to **Normal**, type `Put the B-roll over the part where I say the second trick is to start with your best line` (with your own phrase), **Send**. | "It searched the transcript for the phrase and put the B-roll on a track above the talk." |
| S5 | Type `Add a title 'Three editing tricks' for the first 3 seconds`, **Send**. | "A quick, visible edit." |
| S6 | Scroll to the last real clip on the main track (ignore a sliver of a few ms at the very end, left by the cleanup) and, holding **Shift**, drag its right edge left by about a second (Shift = ripple, so the timeline gets shorter). | "Same project, edited by hand. The agent and I use the same operations." |
| S7 | **Export**, choose a file, wait, **Show in Finder**, play it. | "The export is drawn by the same code as the preview." |

## If something goes wrong

- **A bad proposal:** **Discard**, then **Re-run**.
- **The agent is slow or down:** switch to the backup recording.
- **Export is slow:** show the preview instead.

## Known limits

- No music volume yet (plan 10): music at full volume would drown the speech, so the demo has none.
- The agent may state assumptions in its reply; that is by design (it never asks clarifying questions).
- Indexing takes minutes: never add the files live.
- "Cut all the silences" can leave a sliver of a few ms as the last clip, because silence detection stops just before the end of the file. It is harmless; leave it alone in S6.
