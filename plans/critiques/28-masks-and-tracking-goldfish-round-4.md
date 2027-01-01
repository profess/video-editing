# Goldfish review of plan 28, round 4

Reviewed 2027-01-01. Working-tree git blob `ddd905e9890a3e7e25975c218d9e9d18875fcca1`; HEAD `a387558`. Scope: parts 1 and 4, including shared §4.0. Fresh reader without the design discussion; spec and relevant guidance first, independent findings before round 3. Read-only reviewer; no files changed. Blob unchanged on recheck.

## Verdict

| Part | Result |
|---|---|
| 1 Masks | **Passed**, implementation can begin |
| 4 Faces | **Changes needed**, three findings below |

Recorded user decisions remain fixed. Parts 2 and 3 were read only for interactions; their previous passes are not renewed by this review.

## Comprehension

One source-space mask representation supports crops and limited effects, evaluated at source time and mapped to drawn-picture coordinates for preview/export. Crops precede effects; effect masks mix input and output. Zero width means absence. `set_mask` patches feathering/inversion without replacing geometry when areas are omitted. `was` preserves retained effect identity, masks and animation.

Local face detection creates indexed tracks separated by actual cuts. `blur_faces` creates one dedicated leading effect, adds explicit face selections to earlier selections, and blurs the whole picture outside `searched`. Faceless clips get nothing. `follow_face` selects per shot and writes ordinary keyframes; the document has no live tracking dependency.

## Findings

### R4-1 — High: rounding the cut down can uncover outgoing faces when overlap is unavailable

Spec lines 267, 290, 293, 303. Half-frame correction fixes the earlier zero-offset example, but flooring to milliseconds can switch masks before the displayed frame changes. Overlap normally hides this, except the specified fallback removes overlap when both shots need more than eight areas.

Concrete example:

- Source 30 fps; new shot begins at frame 31.
- Actual nearest-frame switch is `(31 - 0.5) * 1000 / 30 = 1016.666… ms`; specified `cut_shown` is 1016 ms.
- Clip source in 16 ms, timeline start 0, normal speed, project 60 fps.
- At project frame 60, source time is exactly 1016 ms. Displayed source frame is still `round(1016 * 30 / 1000) = 30`.
- With five faces per shot, the no-overlap fallback has already switched to incoming faces. Outgoing faces at different positions are uncovered. Following also moves early, even with mask overlap.

Standing `source_frame`, `source_ms_at`, and `divide` contracts support the calculation. The zero-offset test misses it.

Revision: define boundary evaluation that agrees with the displayed frame for offset and retimed clips. Ceiling merely moves the mismatch to the opposite side. Give the capacity fallback conservative coverage during the rounding interval.

Validation: five faces per shot, source in 16 ms, every project frame around the cut; corresponding follow test and a non-default speed.

### R4-2 — Medium: removing obsolete effects contradicts no edit/no undo

Spec line 282 requires removing an old searched effect when no face appears, yet also says that if every selected clip has no faces there is no edit or undo step. A single faceless clip with an old effect cannot satisfy both.

Revision: no-edit applies only when nothing is added, updated, or removed. Record obsolete-effect removals as an ordinary grouped edit and report them. This preserves the user's no-face/no-effect choice.

Validation: faceless clip with searched effect loses it and undo restores it; without an existing effect, no undo step is created.

### R4-3 — Medium: constant strength changes on animated face effects are unspecified

Spec lines 79, 83, 194–213, 278, 285. Face effects can have animated amounts. `blur_faces(amount_percent: 90)` promises a strength change, but `set_effects` must reject a supplied constant amount while retained amount keyframes exist. The tool does not define whether it rejects or explicitly removes animation first. Recreating the effect silently would bypass preservation.

Revision: specify the outcome. Also say how omitting amount preserves animation during mask refresh or blur/pixelate conversion.

Validation: animate a searched effect, refresh without amount, then request constant amount; verify preservation and the chosen rejection/removal behavior.

## Mathematical checks

Feathered pixel 16 gives approximately 135.47. Containing 1920×1080 in 1080×1920 gives rounded base height 608, covering scale 316, drawn width 3412.8, x at face 0.7 of -63.2%. Vertical target 40% yields the specified -10 offset. Face 0.8 has zoom bound approximately 105.49%, consistent with integer 105. Clip 40–50 s plus padding in a 60 s file gives searched 10–60 s. Cut timing is the exception above.

## Round-3 resolution

| Prior finding | Assessment |
|---|---|
| 1 Cut changes late | Partial: remaining offset/capacity defect R4-1 |
| 2 Sampling ahead of timestamps | Written fix and test present; experiment not rerun |
| 3 Unordered places | Resolved with operation-level validation |
| 4 Hidden face blur removal | Resolved by protected removal and visible row |
| 5 Adding another face | Additive selection and absent-face no-op specified |
| 6 Strength/identity | Constant case resolved; animation remains R4-3 |
| 7 Area reuse | Defined; timing remains R4-1 |
| 8 Multi-selection unclear | Resolved |
| 9 Setting integration | Resolved |
| 10 Disabled effect/type switch | Re-enable and retain one effect explicit |
| 11 Dissolve-only faces | Eligibility and test specified |
| 12 Following arithmetic | Resolved and checked |

## Limitations and resolution

No build, GPU test, Vision run, model evaluation or FFmpeg experiment. Source inspection was limited to standing frame/time and keyframe-evaluation contracts. Part 1 passes at the reviewed revision; part 4 findings remain open and require a revised spec and scoped review.
