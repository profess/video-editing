# Goldfish review of plan 29, round 2

Reviewed 2027-01-01. Working-tree git blob `180323b0f49a3c519ad0b934bcba98159880724d` (unchanged at review completion).

Scope: all five steps. A fresh agent read the specification and relevant AGENTS.md hierarchy, checked narrow source paths, then consulted round 1. No files were changed by the reviewer; no builds, experiments, or tests were run. This report records its findings.

## Verdict

**Changes needed.** The architecture is understandable and most round-1 corrections are incorporated. The fixed enlargement, strict unsupported-slow-motion export rule, configurable 20 GB cache, and experimental gate are accepted requirements.

## Comprehension

Five optional clip settings generate separate picture and sound recipes. Picture processing runs in order: deinterlace, denoise, stabilise, interpolate. Disposable files are keyed by original fingerprint, recipe, padded source range, and maker version; results record original-source start time. Preview uses the original until a suitable result exists, and the session refreshes substitutions when the displayed document changes. A background maker processes one file at a time. Export waits for required files, allows explicit original-file fallback after ordinary failures, and refuses unsupported smooth motion until removed.

## Findings

### R2-1 — High: fresh commits are not replay

Spec line 182 says `replay_group` and `Project::commit` should both use `can_smooth_motion = true` because they repeat checked work. However, `EditorSession::edit()` passes fresh UI requests directly to `Project::commit`, which first applies them through `apply_group`; there is no preceding operation validation with the session context. This would allow a new smooth-motion operation on an unsupported Mac. Disabling a QML switch does not restore shared validation.

Revision: give fresh commits the actual capability through an explicitly named route without Apple dependencies in the core. Reserve permissive replay for already checked sequences. Name how the actual capability reaches the agent context too.

Validation: use the real session/project commit path with capability false; enabling is rejected, removing is accepted, and replay of an accepted proposal works.

### R2-2 — High: waiting export lacks a document and cancellation lifecycle

Spec lines 120 and 138–145 introduce automatic export after preparation while editing continues, without choosing the document at the click or at preparation completion. Changing a strength or deleting a clip cancels obsolete maker work, potentially dropping a pending export's required files or silently changing its output. Existing export captures the request at `start()` and has no waiting state. Only running exports explicitly pin files.

Revision: either capture the saved document and destination at the click and retain its requests/files, or cancel the queued export on saved-document changes and require another request. Define cancellation, project switching, replacement by a second request, and the lifetime of `use_original` choices.

Validation: request during preparation, edit, cancel, and switch projects; only the defined document exports and canceled work never starts later.

### R2-3 — Medium: the recovery control can be unavailable

Spec lines 145, 172, 182, 189, and 208 require removing unsupported smooth motion, but show its switch only below 100% speed and describe it as off on older Macs. A stored true flag can survive an increase to 100%; the document may then be blocked with no visible removal control.

Revision: distinguish enabling from removing. An existing setting must remain visible and removable regardless of capability or speed. Alternatively, scope the blocker to effective interpolation requirements, reconciling the current unconditional rule and test.

Validation: on unsupported hardware, existing true flags at 50% and 100% both have the specified recovery through the UI.

### R2-4 — Medium: copied processing fields need destination validation

Spec lines 181–185 constrain `set_processing` but tell `copy_properties` to copy voice with sound and picture processing with look without saying how destination applicability is checked. Copying voice isolation to a silent video can introduce a setting that `set_processing` rejects. A still or unsupported smooth-motion destination presents similar questions.

Revision: define shared checks for newly copied fields and whether incompatible copies fail atomically or omit fields. State whether copying smooth motion counts as enabling it.

Validation: copy voice processing to a silent destination, picture processing to a still, and smooth motion with capability false.

## Readiness

| Step | Result |
|---|---|
| 1 Mechanism/deinterlacing | Document/cache can start; completion needs R2-2 |
| 2 Voice | Ready after mechanism; prescribed experiments remain |
| 3 Stabilising | Ready after mechanism, with specified experiments |
| 4 Noise/slow motion | Noise ready after mechanism; interpolation trial can start; integration needs R2-1 and R2-3 |
| 5 Operations/agent/window | Needs R2-1 through R2-4 |

## Round-1 resolution

B1–B4 are incorporated: persisted first-frame offset/sink timing, map refresh ownership, spoken voice fixture, conversion boundary and two-pass stabilisation. S1–S5 are incorporated: transition handles, fixed enlargement, failure handling, end-to-end stabilisation test, interpolation factor. S6 has a recorded user decision but its context propagation introduces R2-1 and its recovery needs R2-3. S7–S8 specify missing-file checks and running-export protection; waiting export remains R2-2. S9 names copying/invariants but destination validation remains R2-4. S10 addresses local cut detection and operation answers. M1–M9 are addressed in text: fallback memory, fixture provenance, colour tags, mono output, crop wording, denoise threshold, indexer signal, selector spelling, conditional dependencies.

## Limitations

This verifies specification readiness, not implementation results. Apple APIs, codecs, filter behavior, colour preservation, latency and performance were not independently tested; no new API claim supports a finding. Narrow source inspection covered commit routing, property copying, file clocks and export lifecycle. Voice, stabilisation, HDR and interpolation checks remain future evidence. Neighboring plans were not reviewed; their integrations remain conditional.

## Resolution

Open. Update the specification and obtain a fresh scoped review after substantive fixes.
