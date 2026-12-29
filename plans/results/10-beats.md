# Beat tracker: results, 2026-12-29

Evidence for [plan 10](../10-editing-toolkit.md) §4.2, step (a). `editor-cli analyze` on the two songs, compared by `evals/compare_beats.py`. A beat counts within 50 ms.

| Song | Tempo | On the beat | Off-beat | Known beats found | Bar |
|---|---|---|---|---|---|
| `ahh-yea` | 140 BPM | 100 % | 0 % | 96 % | 90 % on, 45 % found |
| `still-love-you` | 111 BPM | 99 % | 0 % | 96 % | the same |

**Passed.** The first prototype had only 33 % on the beat and 60 % on the off-beat in `still-love-you`: it kept the tempo, but moved between bass drum and hi-hat.

**What made the difference:** the onsets of the bass count as much as those of all bands together, the tempo is judged over four beats instead of one, and changing the distance between beats costs three times as much.

The generated `song.m4a` is found exactly (120 BPM).

**What this doesn't show:** two songs are few. The beats of `still-love-you` come from its audio only: that the bass drum is the beat was not confirmed by ear.
