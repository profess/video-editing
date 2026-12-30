# Results of plan 21: a list of effects per clip

2026-12-30. All five steps of [the plan](../completed/21-effect-list.md) are built. All 746 tests of the preset `app` pass, except `DrawsNewPicturesWhilePlaying`, which needs a display and was skipped; it passed in a real window.

## Playback

`editor --measure-cuts 12 --seconds 25` (`app-release`) with the 4K60 clip of `scripts/make_playback_clips.sh`, its sound silenced, one run each. `--effects` gives every clip a blur, a glow and film grain.

| | Pictures dropped | Bar |
|---|---|---|
| `--effects` | 0 of 732 | 1 % |
| `--effects --dissolve` | 0 of 733 | 1 % |
| neither | 3 of 732 (0.4 %) | – |

**The Mac ran on battery with Low Power Mode on**, not on mains power as the plan asks. That makes it slower, so the bar holds, but the numbers can't be compared with those of plan 10. Work pictures of half the size weren't needed.

Export of 57.6 s: 24.7 s without effects, 44.0 s with them.

## Evaluation

[`eval_agent`](21-agent-eval-2026-12-30.md) with `gemma4-12b`, 5 runs: the new cases 14, 15 and 16 pass 5/5. Of the older ones only case 11 (B-roll) fails, 0/5; it was 0/5 before this plan too ([10-m4](10-m4.md)).

## Looked at

- Every effect with its usual values on a photo of a coast, and on the test footage. None was tuned.
- The real window: the panel, its menu, and glow and grain in the preview, paused.

**Not done:** each effect on moving real footage, on a small clip above another one, and an exported film with five effects by eye. The tests cover small clips, and `Export.MatchesThePreview` compares all frames of a clip with `invert` and `wave`.

## Different from the plan

- Steps 1 and 2 were built together. The look at the real window came after the operation and the panel, so no project file was changed by hand for it.
- `effect_chain` is a `.cpp`, because it needs no Objective-C. What it shares with `frame_drawer.mm` is in `gpu_values`.
- `track_locked` names the field `track_id`, as in all operations on many clips, not `clip_ids.<i>`.
- The time steps of grain and glitch add a hundredth of a step before rounding down, so that a frame exactly on a step isn't rounded to the one before.
- `before` in the shader holds the picture from before the effect only for effects with three passes. Those with two give it back earlier, so that a blur needs two work pictures.
- The blur's samples are two pixels apart, so a hard edge becomes steps of two pixels.
- The catalog has COR-7 as 🟡, not ✅, because whites and blacks are missing.
