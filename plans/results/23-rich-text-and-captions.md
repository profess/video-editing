# Results of plan 23: rich text and captions

2027-01-01. All five steps of [the plan](../completed/23-rich-text-and-captions.md) are built. All 945 tests of the preset `app` pass, except `DrawsNewPicturesWhilePlaying`, which needs a display and was skipped.

## Evaluation

**[`eval_agent`](23-agent-eval-2027-01-01.md) with `gemma4-12b`, 5 runs: the new cases 20, 21 and 22 pass 5/5. Of the older ones, case 9 got worse and isn't solved.** Case 11 (B-roll) fails as [before](22-agent-eval-2026-12-30.md).

| Case | Plan 22 | First run | Second | Third (final) |
|---|---|---|---|---|
| 9: captions 'Part 1' and 'Part 2' at the start of each clip | 5/5, 34 s | 3/5, 178 s | 2/5, 180 s | 0/5, 180 s |
| 12: music underneath | 5/5 | 5/5 | 5/5 | 3/5 |
| 22: yellow title with a black outline | – | 0/5 | 2/5 | 5/5 |

**Case 9** always fails by the time limit of 180 s. Where a run ends, its edits are right. *Found later the same day:* much of it was a bug of the app, which threw away every answer over 90 s and asked again. It is fixed (D-045). The request names two texts for three clips, and the model goes round in circles about that for up to 3,000 tokens (about 110 s at 27 tokens per second) before its first edit. What was tried on the saved request:

- Without the new tools and the new part of the prompt it also circles, but less: 1,030 to 1,450 tokens in four answers.
- Without `split_text` and `join_texts` only, 3 answers were shorter, but 6 more were as long as with them (1,464 tokens up to the time limit). So §5 of the plan (offer these two only to the window) was **not** done: nothing shows that it helps.
- Two other wordings of the prompt didn't help and were dropped.

Whether the tools or the prompt part cost more is not known; that comparison was stopped. The server was also slower in the third run: most cases took longer than in the second.

**Case 12** in the third run: two of five runs trimmed the song to the length of the video, which the check doesn't accept. Five more runs of this case passed 5/5.

**Case 22** failed because the model gave an outline its colour but no width, so nothing was seen. Saying so in the prompt helped only in part. Now a colour alone makes an outline of 8 percent if there is none, and the prompt needs no line about it.

Three full runs were too many. See D-044 for how the evaluations run now.

## Size of the tools

Seven tools and the part "Texts and captions" in the prompt make the first request of case 9 grow from 12,720 to 15,328 tokens (+21 %), counted by the server. The seven definitions have 13,202 of 53,942 characters; `add_captions` (5,081) and `set_text_style` (4,659) have the most, because of the full patch.

## Playback and long projects

Release build, 4K60 clip, on battery with Low Power Mode on.

| Measured | Without captions | With captions | Target |
|---|---|---|---|
| 12 cuts, 25 s: pictures dropped | 0 of 736 | 0 of 736 (40 captions, `highlight`) | at most 1 % |
| 700 cuts: opening | 0.39 s | 0.84 s (2,015 captions) | at most 1 s longer |
| 700 cuts: a step of scrolling, median / worst | 14 / 31 ms | 14 / 43 ms | no visible stutter |
| 700 cuts: a step of dragging a clip, median / worst | 15 / 81 ms | 25 / 413 ms | none set |

So the next word's image isn't painted ahead, and the `Repeater`s keep their plain models. **Dragging a clip among 2,000 captions is noticeably slower,** with one step of 0.4 s. Zooming was not measured.

## Looked at

In the real window: the dialog, the three looks (`plain`, `box`, `highlight`), a caption in the inspector, and the list of fonts when closed.

**Not done:** captions of a real recording from start to end in the window; the fonts on macOS 13, where one may be missing (then the bundled one is used).

## Different from the plan

- Goldfish round 3 was skipped, because the user asked to implement.
- An outline colour alone makes an outline (see case 22).
- `S` on a selected title of one word says that it can't be split, instead of splitting the clip below it.
- The window asks `speech_on` in `src/agent/tools/caption_tools` whether there is speech, because `app` may not include `footage/`.
- One working state for everything instead of one commit per step.
