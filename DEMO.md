# Demo runbook

For the presenter. About three minutes: one project, edited by the agent and by hand, with the agent's work visible, reviewable and undoable. Design and checks: [plans/completed/11-demo-readiness.md](https://github.com/profess/video-editing/blob/web-final/plans/completed/11-demo-readiness.md).

## Before the day

1. **Record the talk:** 1–2 minutes, 1080p, a talking head with natural pauses, at least two "um"s, and one clearly worded phrase to place the B-roll on (the synthetic example says "Okay so, the second trick is to start with your best line"). **Pick a B-roll clip** and name the file `broll.mp4`, so "the B-roll" matches it by name.
2. **Convert if above 1080p or 60 fps** (plan 10 §5): `ffmpeg -i in.mov -vf "scale=1920:1080:force_original_aspect_ratio=decrease:force_divisible_by=2,fps=60" -c:v libx264 -preset veryfast -crf 20 -c:a aac out.mp4`.
3. **Set up the project:** put both files under `data/demo/`, then from the repo root:
   ```
   docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/data:/data" backend \
       python -m scripts.demo_setup --talk /data/demo/talk.mp4 --broll /data/demo/broll.mp4
   ```
   It uploads both, waits (up to 30 minutes) until media and indexes are ready, places the talk on the main track, and prints the project id and editor URL. It fails if any layer fails; the captions layer calls the vision model, so it fails if that model is down.
4. **Preflight:** `docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/data:/data" backend python -m scripts.demo_preflight --project <id>`. Every line must say PASS (API, renderer, model, project start state, media, index, transcript, disk).
5. **Rehearse the script twice** and **record a backup screen capture** of a good run.
6. **Reset to S1 after each rehearsal:** press the header Undo until the timeline shows only the talk clip again. The setup's `add_clip` is itself in the history, so do not undo past it. Empty extra tracks the agent created (e.g. "B-roll", an overlay track) may stay behind after the Undo reset; that is fine, the preflight only checks that no other track has a clip or text. Or run `demo_setup.py` again for a fresh project. Then rerun the preflight.

## On the day, 30 minutes before

1. `docker compose up -d`
2. Run the preflight; all PASS.
3. Open the project URL (`http://localhost:5173/projects/<id>`).
4. Close other heavy apps (the stack, the browser preview and the export share the CPU).

## The script

Type the prompts exactly as written. In S4, use your own phrase in place of the example.

| Step | Do | Say |
|---|---|---|
| S1 | Show the open project: the talk on the main track, both assets "Indexed" in the library. | "An ordinary editor: library, preview, multi-track timeline. Both clips were indexed on upload: transcript, silences, shots." |
| S2 | Agent tab, switch to **Plan**, type `Cut all the silences and the ums and uhs`, Propose. Show the changes list, toggle **Proposed**, scrub across a cut, toggle **Current**, then **Apply**. | "In Plan mode the agent proposes and I review before anything is saved. It used the transcript to find the pauses and fillers. The timeline is visibly shorter." |
| S3 | Click the turn's **Undo agent edit**, then the header **Redo**. | "Everything the agent did is one undo step." |
| S4 | Switch to **Normal**, type `Put the B-roll over the part where I say the second trick is to start with your best line` (with your own phrase), Send. | "It searched the transcript for the phrase and put the B-roll on a track above the talk." |
| S5 | Type `Add a title 'Three editing tricks' for the first 3 seconds`, Send. | "A quick, visible edit." |
| S6 | Scroll to the last real clip on the main track (ignore a sliver of a few ms at the very end, left by the cleanup) and, holding **Shift**, drag its right edge left by about a second (Shift = ripple, so the timeline gets shorter). | "Same project, edited by hand. The agent and I use the same operations." |
| S7 | Export, Start export, Download MP4, play it. | "The export is rendered by the same compositor as the preview." |

## If something goes wrong

- **A bad proposal:** Discard, then Re-run.
- **The agent is slow or down:** switch to the backup recording.
- **Export is slow:** show the preview instead.

## Known limits

- No music volume yet (plan 10): music at full volume would drown the speech, so the demo has none.
- The agent may state assumptions in its reply; that is by design (it never asks clarifying questions).
- Indexing takes minutes: never upload live.
- "Cut all the silences" can leave a sliver of a few ms as the last clip, because silence detection stops just before the end of the file. It is harmless; leave it alone in S6.
- The captions layer calls the vision model, so `demo_setup.py` fails if that model is down.
