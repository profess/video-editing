# Bugs

## Plan tracking

| Field | Value |
|---|---|
| kind | tracker |
| status | completed |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | See legacy narrative below and [phase tracker](../07-execution.md#6-tracker); no review revision is recorded. |
| blocked_by | none |
| next_action | none; retain any accepted limitations documented below. |

A running list of bugs found in use. Newest last.

Each entry has an id (`BUG-NNN`), date, status (`open`, `investigating`, `fixed`, `wontfix`), reporter, summary, steps/evidence, analysis, suspected cause, and next step. Fixed bugs keep their entry, with status `fixed` and a link to the fix or plan.

---

## BUG-001: agent describes the blue shot the user "already deleted"

| Field | Value |
|---|---|
| Date | 2026-11-12 |
| Status | fixed (2026-12-01) |
| Reporter | user |
| Project | "index demo" (`24481216-0c08-4467-936c-203449bfc23b`), asset `event.mp4` (`90c49ebc-06b8-4c88-898f-e8bf8085ab58`) |

### Summary

User: "When I ask the agent to explain it, I already deleted the blue portion of the video, the agent still thought it was a part of the video."

Agent reply (job `7ea7fdb2`, 18:16:40, base version 14):

```
Here's what's in your current video (22 seconds total, all from `event.mp4`):

1. **0:00 – 0:08** — SMPTE color bars with a rainbow-colored line moving diagonally across them, shifting position and angle frame to frame.
2. **0:08 – 0:16** — A dark blue background with a small white square sitting still at the bottom center.
3. **0:16 – 0:22** — A green background with a black rectangle centered on it, completely static.

A few notes:
- The timeline is built from two clips of the same asset: the first plays source 0–16s, the second jumps to source 24–30s (so source 16–24s is skipped).
- There's no text or titles on the timeline yet.
- `talk.mp4` (28.9s, with audio) is in your media library but isn't used in the video.

Want me to change anything — e.g., add titles, cut a section, or bring in the talk clip?
```

### Evidence (read from the running API)

`event.mp4` shots (source time): 0–8 s rainbow line over bars, **8–16 s blue + white square**, 16–24 s static SMPTE bars, 24–30 s green + black rectangle.

**Current document** (`GET /projects/{id}`, version 14). The blue shot is still there:

| Clip | Timeline | Source | Shots shown |
|---|---|---|---|
| `53aff8d2` | 0–16 s | 0–16 s | rainbow bars, **blue** |
| `9f09d420` | 16–22 s | 24–30 s | green |

**History** (`GET /projects/{id}/history`, head = 5):

| Seq | Actor | Operation | Applied |
|---|---|---|---|
| 1–4 | user | `add_clip`, then three `move_clip` | yes |
| 5 | agent (`86bf48c1`) | `remove_ranges` 16000–24000 (static SMPTE bars) | yes |
| 6 | agent (`b15c03c6`) | `remove_ranges` 8000–16000 (blue) | **no (undone)** |

**Agent jobs** (`GET /projects/{id}/jobs`). The blue cut was made three times and undone each time:

| Job | Started | Result version | Ops | Reply (short) |
|---|---|---|---|---|
| `86bf48c1` | 17:44:13 | 8 | cut 16–24 s | "cut out the plain static rainbow color-bar segment (16s–24s)" |
| `8eb17f48` | 17:47:23 | 9 | cut 8–16 s | "Done. I cut out the mostly-blue section" |
| `cacd280e` | 17:49:35 | 9 (no edit) | none | describes a 14 s video, so the cut was live at v9 |
| `b92a0309` | 17:50:53 | 11 | cut 8–16 s | "Cut out the blue portion" |
| `b15c03c6` | 18:13:35 | 13 | cut 8–16 s | "Done — I cut out the blue section" |
| `7ea7fdb2` | 18:16:40 | 14 (no edit) | none | the reply above (22 s, blue present) |

After each blue cut there is one extra version bump with no new history entry (v9 → v10, v11 → v12, v13 → v14). That matches `POST /projects/{id}/undo` (`services/edits.py` `undo` bumps the version and moves `history_head` back; a later edit then deletes the undone entry, which is why only the last seq 6 is left). The last undo landed at 18:14:01 (`updated_at`), 15 s after the third cut. The agent has no undo tool, so these undos came from the UI ("Undo agent edit" button, toolbar Undo, or ⌘Z).

### Conclusion

**(a), high confidence.** The document really contains the blue shot (source 8–16 s at timeline 8–16 s). The agent's description matches the document. The user's deletion did not stick: it was undone after each of the three agent cuts. The footage-log mapping is not at fault: the reply's clip ranges, its skipped range (16–24 s) and its 22 s length are all correct.

Not determined: whether the user meant to undo. The pattern (cut, undo, ask again, three times) suggests they did not realise an undo happened, or did not realise it reverted the cut.

### Contributing factors

- **Stale reply in the agent panel.** After an undo, the old turn still says "Done — I cut out the blue section…". `AgentPanel.tsx` only hides the "Undo agent edit" button (`canUndo` needs `project.version === result.version`); nothing marks the turn as undone. The chat therefore says the cut happened while the timeline says it did not.
- **Two "colour bars" shots.** Shot 1 (rainbow line over bars) and shot 3 (static SMPTE bars) look alike. The first agent cut (seq 5) removed shot 3; the user may not have tracked which bars were cut.
- **Wrong caption for shot 2.** The index says the white square "remains stationary"; it actually falls at 12.0–12.6 s. The agent repeated it ("sitting still"). This does not cause the bug but shows the agent describes captions, not frames (`looked_at` is empty for the explain job).
- **Analysis failure on one run.** Analyze job `43ed5124` failed on the transcript layer (`TypeError: open() got an unexpected keyword argument 'metadata_errors'`). A later run succeeded, and `event.mp4` has no audio, so this is unrelated here.

### Suspected cause

UX, not the footage log: an undo reverted the agent's cut, and the agent panel kept showing the agent's "Done" reply with no sign it was undone.

### Next steps

1. Ask the user whether they pressed Undo / ⌘Z or the "Undo agent edit" button after the cut. If not, look for an unintended undo trigger in the frontend.
2. In the agent panel, mark a turn as undone when its history group is `applied: false` (e.g. "Undone" badge, struck-through op list), using `useHistory` and the job id.
3. When the agent describes the timeline, state which source ranges are cut and which are kept (the explain reply already did this well), and flag look-alike shots.
4. Separately: caption accuracy for motion (shot 2). Consider covering it in the footage eval.

### Fix (2026-12-01)

Next step 2 done: each agent turn finds its history group by `agent_job_id` and shows an **Undone** badge, a dimmed reply and struck-through operations when the group is `applied: false` (or was seen and then discarded by a later edit). Redo removes the badge. Test: `frontend/src/features/agent/AgentPanel.test.tsx` ("marks a turn as undone…"). Next steps 3-4 (describing cut ranges, caption accuracy for motion) are not part of this fix.
