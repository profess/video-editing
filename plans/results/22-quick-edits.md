# Results of plan 22: quick edits

2026-12-30. All five steps of [the plan](../completed/22-quick-edits.md) are built. All 868 tests of the preset `app` pass, except `DrawsNewPicturesWhilePlaying`, which needs a display and was skipped; it passed in a real window.

## Evaluation

[`eval_agent`](22-agent-eval-2026-12-30.md) with `gemma4-12b`, 5 runs: the new cases 17 (mirror a clip), 18 (roll) and 19 (repeat a clip) pass 5/5. Of the older ones only case 11 (B-roll) fails, 0/5, as [before](21-agent-eval-2026-12-30.md). The seven new tools made no old case worse, so all stay offered to the agent. Slip, slide, `replace_clip`, `close_gaps`, `join_clips`, `copy_properties` and `split_at_shots` have no case of their own.

The run used a build from before one small change: `copy_properties` no longer refuses an edit that changes nothing.

## Looked at

In the real window, with pictures from `window_test` and a temporary test: two clips selected, clips switched off, flipped picture, paste, the menu of files for "Replace with…", the list of shortcuts, and waveforms on video and audio tracks.

Zooming with an hour of sound on the timeline took 6 to 15 ms per step, with one step of 170 ms. The file was still being indexed meanwhile.

A new test triggers twelve entries of the menus Edit and Clip and checks that each makes one edit. Slip, slide and close gaps were also run through the classes behind the window.

**Not done:** each command by hand on one project with sound, a text and a locked track. "Replace with…" was seen in the window and its choice of files is tested, but a replacement that succeeds was tested only as an operation.

## Different from the plan

- `copy_properties` onto clips that already look like that is no error. The window sends two requests for a selection with sound and picture, and one of them may have nothing to do.
- The descriptions of `add_clip` and `move_clip` don't mention `overwrite`; its parameter does. The fixtures of the web app's tools hold these descriptions.
- What the commands mean is in `src/timeline/quick_edits`, not in `EditorSession`, so it is tested without a window.
- The list of shortcuts has two columns, because one had become too long.
- `D` switches off all selected clips, or on if the one selected last is off.
- After joining, the joined clip is not selected if only the part after the cut was.
- One commit for everything instead of one per step, as the user wanted.
