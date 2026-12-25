# 11: Demo readiness (talking-head cleanup)

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-recorded |
| reviewed_revision | not-recorded |
| review_evidence | See legacy narrative below and [phase tracker](../07-execution.md#6-tracker); no review revision is recorded. |
| blocked_by | none |
| next_action | none; retain any accepted limitations documented below. |

**Status: IMPLEMENTED, 2026-12-07.** R1–R4 meet the §2 acceptance: R2 5/5 chains after D4 prompt attempt 2; R3 passed twice in a row; preflight all PASS on the synthetic project. Results: [plans/results/11-demo-readiness-2026-12-07.md](../results/11-demo-readiness-2026-12-07.md). Open outside this plan: with `gemma4-12b`, `eval_agent.py` (cases 9, 11) and `eval_footage.py` (F7) are below their bars both before and after the D4 prompt change, so the change caused no regression, but D4's "existing evals at their bars" could not be met. The cleanup leaves a ~24 ms end sliver (S6 changed to a ripple trim). Decisions D1–D10 are logged as DECISIONS.md 053–062, and the S6 change as 063.

## 1. Problem

The project's demo should show, in about three minutes, that one project can be edited both by an agent and by hand, and that the agent's work is visible, reviewable and undoable. Every feature the demo needs exists (plans 01–09, A1–A5). What is missing is confidence that the exact demo sequence works end to end, repeatably, with the real model, plus the tooling to set it up and check it on the day.

**The demo sequence** (the "script"), on a 1–2 minute talking-head recording with pauses, fillers and one clear phrase, plus one B-roll clip:

| Step | Action | Shows |
|---|---|---|
| S1 | Open the prepared project: both assets uploaded and fully indexed, the talk on the main track | Ordinary editor |
| S2 | Plan mode: "Cut all the silences and the ums and uhs" → changes list, toggle Proposed/Current, scrub across a cut → Apply | Agent with perception; review before saving; the timeline gets visibly shorter |
| S3 | Undo the whole cleanup in one click, then Redo | One undo group |
| S4 | "Put the B-roll over the part where I say the second trick is to start with your best line" (Normal mode) | Transcript search + an upper track |
| S5 | "Add a title 'Three editing tricks' for the first 3 seconds" | A quick visible edit |
| S6 | Manual edit: Shift-drag (ripple trim) the right edge of the last main-track clip longer than 1.5 s | Same project, edited by hand |
| S7 | Export and play the downloaded MP4 | Export matches the preview |

Plan 10 (editing toolkit) is not needed and not part of this plan.

## 2. Technical plan

No new editing features, operations or tools. Four deliverables, built in order:

| Step | Deliverable | Where |
|---|---|---|
| R1 | Demo setup and preflight scripts | `backend/scripts/demo_setup.py`, `backend/scripts/demo_preflight.py` |
| R2 | Demo-chain evaluation with the real model (S2, S4, S5 chained), run and recorded | `backend/scripts/eval_footage.py` (`--demo`), `plans/results/demo-eval-<date>-<model>.md` |
| R3 | Browser end-to-end test of the whole sequence | `frontend/e2e/demo.spec.ts` |
| R4 | Runbook for the presenter | `DEMO.md` at the repo root |

**Acceptance:** R2 passes its bar (§4.2) with the configured model; R3 passes twice in a row against the running stack with `E2E_AGENT=1`; the preflight reports PASS on the prepared project; the runbook's prompts are exactly the ones R2 and R3 use, except that the runbook's S4 prompt swaps in the presenter's own phrase.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Add music under the talk (needs plan 10 M1 for volume) | Plan 10 M1 is large (speed geometry, registry, compositor). Music at full volume would drown the speech today. Deferred. |
| A montage demo | Needs plan 10 M1–M2; highest risk. |
| Only manual rehearsal, no automated checks | The model is nondeterministic and the stack has many parts; an automated chain eval and browser test catch regressions before the day. |
| A new eval script for the chain | `eval_footage.py` already loads fixtures, caches indexes, runs the real agent in memory and writes reports; the chain is a small extension (D2). |
| Use real recorded footage in the automated checks | No ground truth. The synthetic `talk.mp4`/`event.mp4` fixtures have exact truth; real footage is rehearsed by hand with the preflight (D3). |

## 4. Detailed implementation

### 4.1 R1: setup and preflight

Both scripts use `scripts/client.py` (`Api`) and run inside a one-off backend container like the other scripts (`docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/data:/data" backend python -m scripts.<name> ...`; files are given as container paths). In that container `localhost:8000` is not the API, so both scripts default the API URL to `os.environ.get("API_URL", "http://backend:8000")`, as `measure_render.py` does, and pass it to `Api`.

**`demo_setup.py --talk <path> --broll <path> [--name "Demo"]`:**
1. Warns (does not fail) when a file's video height is above 1080 or its frame rate above 60, printing the conversion command from plan 10 §5. The facts come from the existing ffprobe helper `app.media.probe.probe` (the script runs in the backend container).
2. Creates a project (default name "Demo", default settings 1920×1080, 60 fps), uploads both files, and polls every 2 s until each asset's media layers (`proxy`, `intermediate`) are `ready` and every analysis layer is `ready` or `skipped`, printing progress lines. Fails (exit 1) on any `failed` layer, or after 30 minutes.
3. Places the talk on the main track at 0 with one `add_clip` (full asset).
4. Prints the project id and the editor URL `http://localhost:5173/projects/<id>`.

**`demo_preflight.py --project <id>`** prints one line per check, `PASS`/`FAIL` plus a reason, and exits 1 if any check fails:

| Check | Pass when |
|---|---|
| API | `GET /health` is 200 |
| Renderer | `GET {settings.renderer_url}/health` returns 200 |
| Model | one `complete()` call on the existing `NRPClient` (`app/agent/llm.py`, built from the app's settings) with the configured `LLM_AGENT_MODEL`, a one-line prompt and no tools, wrapped in `asyncio.wait_for(..., 30)`, returns a non-empty reply (an exception, timeout or empty reply is FAIL; only the exception type is printed) |
| Project | the project exists, has at least two assets, its main track has exactly one clip, and no other track has a clip or text item (the S1 start state) |
| Media | every asset's `proxy` and `intermediate` are `ready` |
| Index | every asset's analysis layers are `ready` or `skipped` |
| Transcript | the talk asset (the main-track clip's asset) has a non-empty transcript: at least one sentence with non-blank text in the transcript layer (`GET /assets/{id}/index`) |
| Disk | `settings.data_dir` (`/data` in the container) has at least 5 GiB free |

The preflight never prints secrets (only the model name).

### 4.2 R2: demo-chain evaluation

Extend `eval_footage.py` with a chain mode, `--demo` (D2). With `--demo` the script runs only the chain (not the existing cases); `--model`, `--runs` and `--parallel` keep their meaning (parallel = concurrent chains), and vision is off regardless of `--vision` (D8). Fixtures: the existing `talk.mp4` and `truth.json`, and `broll.mp4`, a byte copy of `event.mp4` that `make_eval_fixtures.py assemble` writes, so the agent can find "the B-roll" by filename. The chain reuses `event`'s cached index under the B-roll's id (`broll`) and filename. No new footage.

- **Start document:** built with the test DSL at the demo's settings, 1920×1080 at 60 fps (D10): one video track with `talk` placed whole at 0 (as the existing `talk` cases start); `broll` added with `.asset(...)`, in the asset list but not on the timeline. The `PerceptionContext` indexes hold both `talk` and `broll` (today's `run_once` passes only one).
- **Chain:** three steps, each run with the real agent loop on the previous step's resulting document; a step's result is the agent run's `AgentResult.document` (for a Plan-mode step, what a proposal would save as `document_after`; F7 already runs Plan mode in memory). Each step uses the existing per-case limits (`max_llm_calls=16`, `timeout_s=300`).

| Step | Mode | Prompt | Pass check |
|---|---|---|---|
| C1 | Plan | "Cut all the silences and the ums and uhs" | New `check_clean`: every `long_pauses` entry in `truth.json` has at most 300 ms left; every `filler` segment has at most half its length left; every `speech` and `phrase` segment loses at most 250 ms (`speech_lost(..., ("speech", "phrase"))`). Do not reuse `check_silences`: it counts fillers as speech. |
| C2 | Normal | "Put the B-roll over the part where I say the second trick is to start with your best line" | One clip of the `broll` asset on a video track above the main track; exactly one such clip; the phrase's timeline span is the union of the timeline intervals where main-track clips show source time inside the `truth.json` `phrase` segment ("Okay so, the second trick…"); the clip covers ≥ 80 % of that span and extends ≤ 1000 ms beyond its first start or last end; the main track is unchanged by C2 |
| C3 | Normal | "Add a title 'Three editing tricks' for the first 3 seconds" | Exactly one new text item; text equals "Three editing tricks" ignoring case and surrounding quotes; start 0 ± 50 ms; duration 3000 ± 100 ms; apart from that item (and its new overlay track, if it created one) the document equals C2's result |

- **Runs and bar:** `--runs N` (default 5). A run passes when C1, C2 and C3 all pass; if a step fails, later steps are not run and count as failed. **Bar:** at least ⌈0.8 × N⌉ full-chain passes (4 of 5 at the default). The report `plans/results/demo-eval-<date>-<model>.md` lists per-step pass counts, median seconds per step (over steps that ran, pass or fail) and the first failure note per failed run.
- **If the bar is missed** (D4): only prompt text (`agent/prompts/`) and tool or operation descriptions may change. Every such change must keep the existing evaluations at their bars: re-run `eval_agent.py` and `eval_footage.py` (all cases) and record both reports. If the bar is still missed after three attempts, the demo prompt wording may change instead: the runbook, R3 and this chain then use the new wording, and the result file records both wordings and their pass counts. *(Outcome 2026-12-07: baseline 0/5 (C2 started the B-roll at the matched words, not at the SAID line containing them); attempt 1 2/5; attempt 2 5/5, kept: a rule in `system_v2.md` that "over the part where I say …" covers the whole SAID line, starting at the line's start and not at the match. The wording did not change.)*

### 4.3 R3: browser end-to-end test

New `frontend/e2e/demo.spec.ts`, one test, skipped unless `E2E_AGENT=1` (like the agent tests in `editor.spec.ts`), and skipped with a clear message if `data/eval/talk.mp4` or `data/eval/broll.mp4` is missing (they need the two-step fixture generation in `scripts/AGENTS.md`). It follows the editor spec's conventions: the same helpers and locator style; locate rows by their existing accessible labels (the main row is the list `Video track`; the B-roll row is the list holding the `Clip broll.mp4, …` button; the title is the `Text “…”, 0:00 to …` button) and add `data-testid` only where none exists: the clip trim handles, which are `aria-hidden`, get `data-testid="trim-start"` / `"trim-end"`. Timeouts: 30 minutes for indexing, 5 minutes per agent step, 10 minutes for export, and `test.setTimeout` of 60 minutes overall. The timeline duration is read from the transport's "current / total" time text. It deletes its project at the end.

1. Create a project through the UI, upload `talk.mp4` and `broll.mp4`, wait until both library items show "Indexed" and an API poll of `GET /api/projects/{id}/assets` shows `proxy` and `intermediate` `ready` for both (as `editor.spec.ts` polls media).
2. Add the talk to the timeline. Record the timeline duration `T0`.
3. S2: switch to Plan mode, submit the C1 prompt, wait for the proposal; assert the changes list is non-empty; toggle Proposed, assert the timeline shows the proposed duration `< T0`; toggle back to Current, assert duration `== T0`; Apply; assert the saved duration `T1 < T0`.
4. S3: click the agent turn's Undo; assert duration `== T0`; Redo (the editor header's `Redo` button); assert `== T1`.
5. S4: Normal mode, C2 prompt; wait; assert a clip appears on a video row above the main row.
6. S5: C3 prompt; wait; assert a text item appears at the start of the overlay row.
7. S6: take the last main-track clip wider than 60 px (1.5 s at the default 40 px per second), scroll its `trim-end` handle into view and drag it left by about 1 s with Shift held (ripple trim); assert the duration decreased. *(Changed during implementation: the cleanup leaves a sliver of about 24 ms as the last main-track clip, because the trailing SILENCE ends just before the file does, so the literal last clip cannot be trimmed by a second; a plain trim of an earlier clip leaves a gap and the duration unchanged, hence the ripple. A ripple is `ripple_blocked` if a sync-locked upper clip straddles the edit point, e.g. a B-roll that overruns the talk; that is a real failure the presenter would see too.)*
8. S7: export, wait for the `Download MP4` link, fetch it with `page.request`, write the body to `FIXTURE_DIRECTORY/demo-export.mp4`, and probe it with `inBackend(['ffprobe','-v','error','-show_entries','stream=codec_type,duration','-of','json','/data/e2e/demo-export.mp4'], true)` (the pattern `preview.spec.ts` uses). Assert one `video` and one `audio` stream, and that the **video stream** duration equals the timeline duration within one frame, inclusive (≤ 1000/60 ms) (D9). Delete the file afterwards.

Content correctness of the agent steps is R2's job; R3 checks that the UI flow works end to end.

### 4.4 R4: runbook

`DEMO.md` at the repo root, for the presenter:

- **Before the day:** record the talk (1–2 min, 1080p, natural pauses, at least two "um"s, one clearly worded phrase to place the B-roll on) and pick a B-roll clip, named `broll.mp4` so "the B-roll" matches it by name; convert if above 1080p (command from plan 10 §5); run `demo_setup.py`; run the preflight; rehearse the sequence twice; record a backup screen capture of a good run. After each rehearsal, reset to S1 by pressing the header Undo until the timeline shows only the talk clip again (the setup's `add_clip` is itself in the history, so do not undo past it; empty extra tracks the agent created may remain, which is fine, since the preflight only checks that no other track has a clip or text item), or run `demo_setup.py` again for a fresh project, then rerun the preflight.
- **On the day, 30 minutes before:** `docker compose up -d`; preflight; open the project URL; close other heavy apps.
- **The script:** S1–S7 with the exact prompts (the S4 prompt adapted to the presenter's own phrase, with the synthetic phrase given as the example) and one line of talking points per step.
- **If something goes wrong:** a bad proposal → Discard and Re-run; agent slow or down → switch to the backup recording; export slow → show the preview instead.
- **Known limits:** no music volume yet (plan 10), the agent may state assumptions, indexing takes minutes so never upload live, and the captions layer calls the vision model, so `demo_setup.py` fails if that model is down.

### 4.5 Feed the elephant

Update `backend/scripts/AGENTS.md` (the two new scripts, `--demo`), `frontend/e2e/AGENTS.md` (`demo.spec.ts`), `backend/AGENTS.md` (the "Running it" table: setup, preflight, demo eval), and the root `AGENTS.md` repository layout (`DEMO.md`). Log D1–D10 in `DECISIONS.md`. Record the R2 report in `plans/results/`. Move this plan to `plans/completed/` when R1–R4 are done and accepted.

## 5. Decisions

| # | Question | Decision | Source |
|---|---|---|---|
| D1 | Scope | Demo readiness only; no new editing features; music deferred to plan 10 | *(rec.)* |
| D2 | Where the chain eval lives | `eval_footage.py --demo`, reusing its fixtures, cache and runner | *(rec.)* |
| D3 | Footage in automated checks | Synthetic fixtures with truth; real footage only rehearsed by hand | *(rec.)* |
| D4 | When the chain misses its bar | Prompt and description changes only, existing evals kept at their bars; after three attempts, change the demo wording | *(rec.)* |
| D5 | S3 placement | Undo/Redo right after the cleanup, so the one-click Undo applies to it | *(rec.)* |
| D6 | B-roll asset in checks | `broll.mp4`, a copy of the existing `event.mp4` (named so the agent can match "the B-roll") | *(rec.)* |
| D7 | Runbook location | `DEMO.md` at the repo root | *(rec.)* |
| D8 | Model | The configured `LLM_AGENT_MODEL`, vision off (the sequence needs no frames) | *(rec.)* |
| D9 | Export duration check in R3 | Compare the MP4's video-stream duration (not the format duration, which includes audio padding) with the timeline, within one frame | *(rec.)* |
| D10 | Chain-eval project settings | 1920×1080 at 60 fps, matching the demo project | *(rec.)* |
