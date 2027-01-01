# Goldfish review of plan 27, round 3

Reviewed 2027-01-01. Working-tree git blob `35eb72a51d35e3342a2fc7aeb2c1e8731280d8c2`; HEAD `a387558`. Scope: part 2, §4.5–4.9, including audio §4.7a. Fresh review of spec and relevant AGENTS.md hierarchy, narrow header inspection, then round 2 after initial findings. Reviewer changed no files.

## Verdict

**Changes needed.** Five remaining issues concern reversed hold keyframes, short loop jumps, exact recovery after two reversals, audible speed limits, and a contradictory test. The independent reverse-decoder experiment can start. User decisions about audible retiming, exact fitting, timeline trimming and backwards keyframes are fixed.

## Comprehension

Piecewise-linear maps convert elapsed clip milliseconds to source time. Shared document helpers own mapping, classification, cutting and simplification. Operations construct ramps, reversals, freezes, loops, boomerangs and exact fits. Trimming retains a timeline interval. Simple forward maps canonicalize to whole-percent speed when the duration matches.

Animation remains tied to source moments; reversed editing converts ordering and easing, while mixed-direction clips reject new animation. Playback selects source frames with endpoint and jump rules; reverse decoding fills bounded windows and loop rounds alternate decoders. Pitch-preserved sound overlaps 40 ms grains every 20 ms, anchored to the map with bounded correlation alignment; freezes and unsupported speeds are silent. Preview and export share this path.

## Findings

### R3-1 — High: reversed hold conversion is not lossless

Spec lines 224–229. Normal curve reversal transfers/mirrors the curve to the next source-order keyframe; existing hold instead remains on its original entry. These can demand two different curves in one field.

Source-order example: `(0, ease_in), (100, hold), (200, ease_out), (300, linear)`. Reversing the source 0–100 segment requires `ease_out` on the timeline-order source-100 entry, but the hold exception also requires `hold` there. Thus `in_time_order` followed by `in_source_order` cannot preserve both, and adding or changing an unrelated keyframe can destroy a curve.

Revision: define lossless internal curve ownership, or edit untouched stored segments without a lossy round trip. Separate internal metadata need not change the document schema.

Validation: reverse this example, change only a value or add a keyframe on another segment, and preserve both hold and neighboring easing. This does not request new backwards hold support.

### R3-2 — High: jump heuristic misses short loop resets

Spec lines 185, 195, 260, 275, 278, 287, 313. `is_jump` requires exactly 1 ms and magnitude over 1600%. But a 10 ms source range played at 25% lasts a legal 40 ms. Looping twice yields `(0,0), (40,10), (41,0), (81,10)`. The reset is only 1000%, so it is classified as ordinary reverse playback.

Consequences: jump-frame rule, round increment, alternate decoder/preparation and post-jump audio selection do not apply.

Revision: represent discontinuities unambiguously for every supported span, through trimming and reversal. Merely lowering the slope threshold can misclassify legitimate segments.

Validation: short source range stretched to legal duration, then loop; check classification, decoder round, frame selection and trimming at reset. Round-2's long high-speed example is fixed, but the heuristic remains incomplete.

### R3-3 — Medium: two reversals cannot restore the original speed from endpoints alone

Spec lines 194, 258, 348, 353. Source 0–1000 ms at 1600% has rounded duration 63 ms. Inferring speed from endpoints yields `round(1000 * 100 / 63) = 1587%`, which also reproduces 63 ms and is accepted by `plain`. Two reversals therefore change 1600% to 1587%.

Multiple speeds share one rounded duration; endpoints cannot identify the original uniquely.

Revision: preserve restoration information or explicitly narrow the guarantee to a defined equivalence with canonicalized speed. The current exact-restoration promise is unsupported.

Validation: add this short fast case alongside 300% and 200% examples.

### R3-4 — Medium: rounding silences an audible boundary-speed clip after reversal

Spec lines 204, 295, 311–313. A 1001 ms range at 400% rounds to 250 ms. Its reversed line has effective speed 400.4%, exceeding `is_line_heard`'s hard 400% bound. An originally supported clip becomes entirely silent.

Revision: define quantization behavior at audible limits, distinguishing rounding from intentionally unsupported speed. Share it between silence classification, grain selection and reporting.

Validation: reverse 400% clips whose lengths round up and down, including 1001 ms. Supported boundary speeds stay audible; deliberately unsupported speeds stay silent.

### R3-5 — Low: short-ramp test violates minimum duration

Spec lines 264 and 354. Operations reject a result shorter than one frame, but the table expects source 0–20 ms to ramp successfully to 10 ms. At default 60 fps this is illegal.

Revision: make it explicitly a helper-level test, choose a suitable explicit frame rate, or use a legal-duration duplicate-rounding case.

## Readiness

| Step | Result |
|---|---|
| 2a Points/readers | Needs jump, canonicalization and audio-limit contracts |
| 2b Reverse-decoder experiment | Ready independently: window, retention, exactness, fixtures and stop condition are concrete |
| 2c Operations/trim/keyframes | Needs R3-1 through R3-3 and test correction R3-5 |
| 2d Playback/export | Nearly ready; short-loop contract remains |
| 2e Sound | Needs audio-limit and jump rules; listening/performance experiment remains |
| 2f Window/agent | Nearly ready; keyframe conversion and speed normalization remain |

## Round-2 resolution

Findings 1–4 have explicit frame clamp, freeze range, decoder-round and reverse-store rules; short jumps remain R3-2. Finding 5's steep-normal-line example is fixed but short resets remain. Finding 6's edge trimming is defined if jumps are recognized. Findings 7–9 resolve exact fits, copy restrictions and simplification of pieces. Finding 10 remains partial (R3-3). Findings 11–12 resolve prompt distinction, inspector and trim descriptions. Finding 16 fixes frame-time origin. Finding 17's existing hold solution remains lossy (R3-1). Findings 18–23 specify range traversal, drag minimum, memory costs, forward reset behavior, ramp menu and freeze-reset error. Part-1 findings were outside scope.

## Checks and limitations

The ramp integral gives 500 ms duration and source 375 ms at 250 ms for the principal 100–300% example. Mirrored easing gives the stated 112.5. Counterexample arithmetic above was checked against the written rules. Relevant hierarchy was read; narrow source inspection covered `properties.hpp`, `audio_plan.hpp` and `mixer.hpp`. No builds, playback measurements, frame rendering, audio generation or listening. Prototype results are reported evidence, not reproduced results; reproducibility and the five-voice target remain implementation checks.

## Resolution

Open. Revise part 2 and obtain a fresh scoped review. Part 1 retains its earlier pass.
