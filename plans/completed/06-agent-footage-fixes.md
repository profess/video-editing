# 06: Agent footage fixes (vision gate, silences, fillers)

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

Status: **implemented 2026-12-01**; all acceptance criteria met (§7). Backend only. A follow-up to [03](03-sprint-3-footage-index.md) §7. All decisions in §5 are confirmed by the user (2026-12-01). Where §2 and §4 word something differently, **§4 is canonical** (it holds the exact text to write).

Read first: [backend/AGENTS.md](../../backend/AGENTS.md); `backend/app/agent/AGENTS.md`; `backend/app/media/analysis/AGENTS.md`; `backend/scripts/AGENTS.md`.

## 1. Problem

Three problems came out of the sprint 3 footage evaluation ([results](../results/footage-eval-2026-11-12-gemma4-12b.md)):

1. **Live bug.** The configured agent model, `qwen3-small`, is text-only. The agent job still gives it `view_frames` and a frame source, and the prompt tells it to look at frames. If it calls `view_frames`, the loop sends images, and the request fails with an LLM error. That can happen on any project with indexed footage.
2. **F1 "Cut all the silences" (0/5).** The agent cut the gaps between SAID lines instead of the SILENCE ranges. Whisper's word timing for the filler after the first pause starts about 400 ms early (it absorbs part of the pause), so about 400 ms of that pause remained.
3. **F2 "Remove the ums and uhs" (0/5).** Whisper wrote "Uh." as "Ah,", so `find_in_transcript("uh")` found nothing. Fillers are also easy for Whisper to drop entirely.

## 2. Technical plan

**A. Gate vision on an explicit setting.** Add `LLM_AGENT_VISION` (default `false`). When it is false:
- the agent job builds its perception context **without a frame source**;
- `view_frames` is **left out of the tool list**;
- the prompt's "seeing" rules are the **no-vision** variant: use SHOT captions for visual requests, and state the assumption made;
- **no text the model sees mentions `view_frames`**: not the prompt, not the footage log's truncation note.

No image message can be produced, so the bug cannot happen. Set it to `true` together with `LLM_AGENT_MODEL` when switching to a vision model.

**B. Silences come from SILENCE ranges.** A prompt rule says to pass the SILENCE ranges to one `remove_ranges` call unchanged and never cut the gaps between SAID lines. A `get_silences(start_ms?, end_ms?, min_ms=500)` perception tool makes silences available when the footage log is truncated for length, and lets the agent filter short pauses.

**C. Fillers get a dedicated tool and better transcription.**
- **`find_fillers()` perception tool** (no params) returns every filler word on the timeline, with exact times. Deterministic, one call, independent of how Whisper spelled it (§4.3 defines a filler, including elongated spellings such as "Ummm").
- **Prompt rule:** call `find_fillers` and cut **every** range it returns with one `remove_ranges` call. Because Whisper's spellings are unreliable, a request that names some fillers ("the ums and uhs") means all of them; fillers are kept only when the user explicitly excludes them ("only the ums", "keep the hmms").
- **Whisper keeps fillers:** pass an `initial_prompt` written with disfluencies. This is a known way to stop Whisper cleaning up "um"/"uh". Bump `transcript.VERSION` to 2. Existing assets keep their v1 transcript until re-analyzed. Re-analysis is manual (open decision B7 in [open-decisions.md](../open-decisions.md): an analyzer `VERSION` bump never re-runs old assets): `POST /assets/{id}/analyze {"layers": ["transcript"]}`.

**Scope: main track only.** `map_to_timeline` reads only `doc.main_track` (document v2, plan 07-a1), so `get_silences` and `find_fillers` see only the main track's clips, as the footage log and the other perception tools do.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Infer vision support from the model name (a list in code) | Model names and NRP aliases change. An explicit setting next to `LLM_AGENT_MODEL` is clearer and testable. |
| Probe the model for image support at startup | A network call at startup and a flaky signal. Configuration is enough. |
| Fix silences by padding SAID timings | Treats the symptom. The SILENCE layer already has the right answer. |
| Only a prompt rule for fillers (list the spellings) | Small models skip spellings or call `find_in_transcript` 14 times. One tool is reliable. |
| Use word-level confidence or a filler classifier | Overkill for now. Whisper with the disfluent prompt plus a word list covers the evaluation. |
| Remove only the fillers the user named ("ums and uhs" → um/uh only) | Whisper's spellings are unreliable ("uh" → "Ah,"), so the agent would miss the fillers F2 is about. |
| Fixed list of exact spellings, or a regex | A fixed list misses "Ummm"/"Hmmm"; a regex is harder to read and test. Collapsing repeated letters before a list lookup covers elongations simply. |

### Known limitations (accepted)

- "Ah" as a real interjection ("Ah, I see") counts as a filler and is removed.
- Hyphenated forms ("uh-huh", "mm-hmm") normalize to two tokens and are not matched.
- `initial_prompt` can make Whisper hallucinate prompt-like text over silent audio. The silences layer is unaffected; if the eval shows it, record it in the results file.
- Assets with a v1 transcript have fewer fillers until they are re-analyzed.
- `system_v2.md` is edited in place, so earlier eval reports that used it refer to an older text. That is acceptable: git history holds the old text.

## 4. Detailed implementation

All paths are under `backend/`.

### 4.1 Vision gate

| File | Change |
|---|---|
| `app/config.py` | `llm_agent_vision: bool = False`. |
| `.env.example` (repo root) | `LLM_AGENT_VISION=false`, with a comment: "true only if LLM_AGENT_MODEL accepts images (enables view_frames)". |
| `app/jobs/handlers.py` (`run_agent_job`) | `frames=FfmpegFrameSource(...) if deps.settings.llm_agent_vision else None`, and `view_calls_left=deps.settings.agent_max_view_calls if deps.settings.llm_agent_vision else 0`. |
| `app/agent/perception.py` | `PerceptionSpec` gains `needs_vision: bool = False`; the `view_frames` spec sets it to `True`. (`OperationSpec` does not get the field.) |
| `app/agent/tools.py` | `tool_definitions(*, vision: bool)`: the flag is **required** (no default, so no caller can get the unsafe list by accident). When `vision` is false it leaves out every `PerceptionSpec` with `needs_vision=True`; operations and read tools are unaffected. Update the two existing callers: `app/agent/loop.py` and `tests/unit/test_agent_loop.py:191` (which passes `vision=True`). |
| `app/agent/loop.py` | `vision = perception.frames is not None`; `tool_definitions(vision=vision)`. The system prompt fills a new `{seeing}` placeholder with `SEEING_WITH_FRAMES` or `SEEING_WITHOUT_FRAMES`; `{seeing}` is replaced **first**, before `{project}`, `{assets}` and `{footage}`, so text inside those can't inject a placeholder. `_Session` derives the same flag from `self.perception.frames is not None`; `_Session.execute` answers a `needs_vision` tool called without vision exactly like an unknown tool (`unknown_tool`, "no tool named 'view_frames'"), which is defense in depth: no handler runs and no image is produced. |
| `app/agent/prompts/system_v2.md` | Edited in place (unreleased). The "Seeing the footage" section becomes exactly the text below. |
| `app/agent/footage_log.py` | The truncation note becomes `f"Log truncated at {format_ms(start)} = {start}: use get_transcript and get_silences for later parts."` (no `view_frames`). `tests/unit/test_footage.py:149` asserts only the prefix and keeps passing. |

**Canonical "Seeing the footage" section of `system_v2.md`** (replaces the current six bullets; the lines before and after it are unchanged):

```
Seeing the footage:
- The footage log below lists what is in the video, in timeline times: SHOT (a shot and what it shows), SAID (speech), SILENCE (no sound). Its times are exact; reuse the ms values.
- For "where I say ..." edits, use find_in_transcript and get_transcript (word-level times). Cut at the given ms values.
- To cut silences, pass the SILENCE ranges (from the log or get_silences) to one remove_ranges call, exactly as given. Never cut the gaps between SAID lines: word timings around pauses are imprecise.
- To remove filler words (um, uh, ah, er, hmm...), call find_fillers and cut every range it returns with one remove_ranges call. The transcript spells fillers inconsistently ("uh" may appear as "ah"), so a request that names some fillers ("the ums and uhs") means all of them. Leave some out only if the user explicitly excludes them ("only the ums", "keep the hmms").
{seeing}
- After an edit, the times in the log below are out of date. Tool results contain the updated project, and the footage tools always use the current timeline.
- If the log says a file is still being indexed, say so when it matters for the request.
```

**Prompt variants**, as module constants in `loop.py` (each is whole bullet lines, no trailing newline), so tests can assert them:

- `SEEING_WITH_FRAMES`:
  ```
  - For anything visual, find the candidate SHOT in the log, then call view_frames on it. Narrow the range with more view_frames calls until neighbouring frames are at most 500 ms apart before you cut on a visual event.
  - view_frames shows the source video only, without the project's text overlays.
  ```
- `SEEING_WITHOUT_FRAMES`:
  ```
  - You cannot look at frames. For visual requests, use the SHOT captions; if they are not specific enough, make your best guess and say exactly what you assumed.
  ```

With vision off, the prompt (including the footage log) contains no "view_frames".

### 4.2 Silences

New in `app/agent/perception.py`, registered in `PERCEPTION_TOOLS` after `find_in_transcript`:

```python
MAX_CUT_RANGES = MAX_RANGES  # from app.operations.remove_ranges (500): one remove_ranges call's worth

class GetSilencesParams(BaseModel):
    """Return the silent ranges (no sound) on the current timeline, each with its exact
    timeline start and end (ms). Optionally only between start_ms and end_ms, and only
    pauses of at least min_ms. To cut silences, pass these ranges unchanged to one
    remove_ranges call."""
    start_ms: Ms | None = Field(None, ge=0, description="Timeline start (ms). Default: start of the timeline.")
    end_ms: Ms | None = Field(None, ge=0, description="Timeline end (ms). Default: end of the timeline.")
    min_ms: Ms = Field(500, ge=0, description="Shortest silence to return (ms).")
    # model_validator: if both start_ms and end_ms are given, end_ms > start_ms
    # ("end_ms must be greater than start_ms"). Either may be given alone.
```

Behavior of `get_silences(doc, p, pctx)`:
1. `tl = _footage(doc, pctx)`; range = `[p.start_ms or 0, p.end_ms or +∞)`.
2. Take each `tl.silences` item that **overlaps** the range, **clamp** it to the range, then keep it only if its clamped length `end − start ≥ p.min_ms`.
3. Timeline order. Return `{"silences": [{"start_ms", "end_ms"}, ...]}` with at most `MAX_CUT_RANGES`; if there are more, add `"truncated_at_ms"`: the start of the first one left out.
4. Merge in `_silences_note(tl, found)`:
   - files whose `silences` layer is pending → `{"pending": [sorted names], "note": "silence detection is still running for these files"}`;
   - otherwise, if nothing was returned → `{"note": f"no silence of at least {p.min_ms} ms found in the range (or no audio, or silence detection failed)"}`;
   - otherwise `{}`. A pending **transcript** does not produce a note here.

### 4.3 Fillers

New in `app/agent/perception.py`, registered after `get_silences`:

```python
FILLER_WORDS: frozenset[str] = frozenset({"um", "uh", "uhm", "ah", "er", "erm", "hm", "m", "mhm"})
"""Filler spellings with repeated letters collapsed: um/umm/ummm → um, hmm → hm, mm/mmm → m."""

def _collapse(token: str) -> str:
    return re.sub(r"(.)\1+", r"\1", token)

def is_filler(text: str) -> bool:
    tokens = normalize_tokens(text)
    return len(tokens) == 1 and _collapse(tokens[0]) in FILLER_WORDS

class FindFillersParams(BaseModel):
    """Return every filler word (um, uh, ah, er, hmm, in any spelling) on the current
    timeline, each with its exact timeline start and end (ms). Cut them with one
    remove_ranges call."""
```

`find_fillers(doc, p, pctx)` returns `{"fillers": [_word_dict(w) for w in fillers[:MAX_CUT_RANGES]], "total": len(fillers)}` merged with `_transcript_note(tl)`, where `fillers = [w for w in tl.words() if is_filler(w.text)]` in timeline order. `text` is the word as transcribed (`word.text.strip()`, e.g. `"Hmm."`), as `_word_dict` already does.

| File | Change |
|---|---|
| `app/media/analysis/transcript.py` | `INITIAL_PROMPT = "Umm, let me think, uh, like, hmm... okay, so, er, here's what I mean."`, passed as `initial_prompt=INITIAL_PROMPT` to `model.transcribe(...)`; `VERSION = 2`. |

### 4.4 Evaluation

| File | Change |
|---|---|
| `scripts/eval_footage.py` | `--vision / --no-vision` (`argparse.BooleanOptionalAction`), default `get_settings().llm_agent_vision`. Without vision: `frames=None`, `view_calls_left=0`; the report title ends with " (no vision)"; the report file is `footage-eval-<date>-<model>-novision.md` (so it doesn't overwrite a vision run); F4 and F5 are shown as "not gated (needs vision)" and left out of the Overall verdict. With vision, the report is unchanged. The transcript cache rebuilds itself, because `INDEX_VERSION` includes the transcript `VERSION`. |

Runs, with reports in `plans/results/`:
1. `eval_footage --model qwen3-small --no-vision`: the model that serves users today.
2. `eval_footage --model gemma4-12b --vision`: to see whether F1 and F2 now pass with vision on.
3. `eval_agent --model qwen3-small`: the text regression.

**If a gated eval case misses its bar (V2–V4):** change only the prompt wording (§4.1 text), at most **3 rounds**, recording every run in `plans/results/`. If a case still misses after that, record it as a known gap in the results file and in `plans/completed/03-sprint-3-footage-index.md` §7, and ship anyway. V1 and V5 are hard gates: the change does not merge without them.

### 4.5 Tests

| Where | Test |
|---|---|
| `app/agent/llm.py` (`FakeLLMClient`) | Add `self.tools_requests: list[list[ToolDef]] = []` in `__init__` and `self.tools_requests.append(list(tools))` in `complete`, so tests can assert the offered tools. |
| `tests/conftest.py` | The harness passes `llm_agent_vision=False` to `Settings(...)` explicitly, so a developer's `.env` can't change the tests. |
| `tests/unit/test_perception.py` | `find_fillers`, table-driven over the DSL index `said(s(0), s(6), "Um okay so ah hello Hmm.")` on a full-length clip → `[("Um", …), ("ah", …), ("Hmm.", …)]` with timeline times. More rows: "Ummm" and "mmm" are fillers; "umbrella", "ahead", "Mm-hmm" are not. Fillers inside a part of the clip that was cut away are not returned, and those after a cut have shifted timeline times. A pending transcript gives the `_transcript_note` note. |
| `tests/unit/test_perception.py` | `get_silences`, table-driven: no params → all silences ≥ 500 ms; `min_ms` filters short ones; `start_ms`/`end_ms` alone and together; a silence crossing the range edge is clamped, then filtered by its clamped length; `end_ms ≤ start_ms` is rejected; pending silences layer → note; pending transcript only → no note; nothing found → the "no silence" note. |
| `tests/unit/test_agent_loop.py` | `tool_definitions(vision=False)` has no `view_frames` but has `get_silences` and `find_fillers`; `vision=True` has all three. Without frames, the system prompt contains `SEEING_WITHOUT_FRAMES` and not "view_frames"; with frames it contains `SEEING_WITH_FRAMES`. A scripted `view_frames` call without vision returns `unknown_tool`, and no user image message is appended. |
| `tests/unit/test_footage.py` | The truncation note mentions `get_silences` and not `view_frames`. |
| `tests/integration/test_api_analysis.py` | (a) The agent job with default settings: `"view_frames" not in {t["function"]["name"] for t in harness.llm.tools_requests[0]}` and `"view_frames" not in harness.llm.requests[0][0]["content"]`. (b) Same setup as `test_the_agent_job_reads_the_index_and_cuts_with_remove_ranges` (10 s asset, words " um" 2000–2400 and " okay" 2400–3000, ready rows); script `find_fillers` → `remove_ranges([{2000, 2400}])` → reply. Assert the `find_fillers` tool result contains `"start_ms": 2000, "end_ms": 2400`, the job succeeded, and the main track holds the asset's source 0–2000 ms then 2400–10000 ms (9600 ms total). |
| `tests/unit/test_analysis_parsers.py` | `transcript.VERSION == 2` and `{"umm", "uh"} <= set(normalize_tokens(INITIAL_PROMPT))`. This guards the agreed behavior, not Whisper. Whether `transcribe` receives `initial_prompt` is not unit-tested (it needs the real model); the footage eval covers it. |

### 4.6 Docs (same change)

- `backend/app/agent/AGENTS.md`: the vision gate (`needs_vision`, `{seeing}`, `tool_definitions(vision=...)`), the new tools and `FILLER_WORDS`/`is_filler`, `FakeLLMClient.tools_requests`, the footage log's truncation note; replace the gotcha "The agent model must accept images for `view_frames`" with "Never offer image tools to a text-only model: `view_frames` exists only when `LLM_AGENT_VISION=true`."
- `backend/app/media/analysis/AGENTS.md`: the initial prompt and `VERSION` 2.
- `backend/AGENTS.md`: the Model section gets `LLM_AGENT_VISION`; the perception tools table gets `get_silences` and `find_fillers` (and notes `view_frames` is vision-only); rewrite the line '"Cut the silences" = footage log or `get_transcript` → one `remove_ranges` call. Filler removal …' to: '"Cut the silences" = the SILENCE ranges (footage log or `get_silences`) → one `remove_ranges` call. "Remove the fillers" = `find_fillers` → one `remove_ranges` call. "Cut where I say X" = `find_in_transcript` → `remove_ranges`.'
- `backend/app/AGENTS.md`: the `agent/` line lists the perception tools as `get_transcript`, `find_in_transcript`, `get_silences`, `find_fillers`, `view_frames` (vision only).
- `backend/app/jobs/AGENTS.md`: `run_agent_job` passes a frame source only when `LLM_AGENT_VISION=true`.
- `backend/app/media/AGENTS.md`: "the agent job gives the agent an `FfmpegFrameSource` for `view_frames` when `LLM_AGENT_VISION=true`".
- `backend/scripts/AGENTS.md`: `--vision/--no-vision`, the `-novision` report name, F4/F5 not gated without vision.
- `plans/completed/03-sprint-3-footage-index.md` §7: link to this plan and its results.

### 4.7 Acceptance criteria

- **V1.** With default settings, no agent request ever contains an image, `view_frames` is not offered, and neither the prompt nor the footage log mentions it. Covered by unit and integration tests. **Hard gate.**
- **V2.** Footage evaluation with `qwen3-small --no-vision`: F1, F2, F3 at least 4/5 each. F6 is reported (expected to pass). F4 and F5 are reported, not gated: they need vision or captions.
- **V3.** Footage evaluation with `gemma4-12b --vision`: F1, F2, F3 at least 4/5. F5 remains a known gap (plan 03 §7).
- **V4.** `eval_agent.py --model qwen3-small` still passes (at least 4/5 per case).
- **V5.** Backend `make test lint typecheck` is green. **Hard gate.**

A miss on V2–V4 follows the iterate-then-ship rule in §4.4.

## 5. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| F-a | How vision support is known | Explicit `LLM_AGENT_VISION` setting, default `false` | user, 2026-12-01 |
| F-b | Visual requests without vision | Use SHOT captions, best guess, state the assumption | user, 2026-12-01 |
| F-c | Silences | Prompt rule + `get_silences` tool | user, 2026-12-01 |
| F-d | Fillers | `find_fillers` tool; removes all fillers by default | user, 2026-12-01 |
| F-e | Whisper | `initial_prompt` with disfluencies, transcript `VERSION` 2; old assets re-analyzed manually | user, 2026-12-01 |
| F-f | Prompt file | Edit `system_v2.md` in place (unreleased) | user, 2026-12-01 |
| F-g | Filler scope | A request naming some fillers ("ums and uhs") removes all of them; only an explicit exclusion keeps some | user, 2026-12-01 (goldfish review) |
| F-h | Filler matching | Collapse repeated letters, then look up a fixed list; hyphenated forms not matched | user, 2026-12-01 (goldfish review) |
| F-i | Eval gate misses | Iterate on prompt wording at most 3 rounds, then record a known gap and ship; V1 and V5 are hard gates | user, 2026-12-01 (goldfish review) |

## 7. Results (2026-12-01)

| Criterion | Result | Report |
|---|---|---|
| V1 vision gate | Unit + integration tests pass; with default settings no request offers `view_frames` or mentions it | `tests/unit/test_agent_loop.py`, `tests/integration/test_api_analysis.py` |
| V2 `qwen3-small --no-vision` | **PASS**: F1 5/5, F2 5/5, F3 5/5, F6 5/5; F4 5/5 (not gated); F5 0/5 (not gated, needs vision) | [footage-eval-2026-12-01-qwen3-small-novision.md](../results/footage-eval-2026-12-01-qwen3-small-novision.md) |
| V3 `gemma4-12b --vision` | F1 5/5, F2 5/5, F3 5/5, F4 5/5, F6 5/5; F5 0/5 (known gap, plan 03 §7; timeouts and splits at the shot cut) | [footage-eval-2026-12-01-gemma4-12b.md](../results/footage-eval-2026-12-01-gemma4-12b.md) |
| V4 `eval_agent --model qwen3-small` | **PASS** 50/50 | [agent-eval-2026-12-01-qwen3-small.md](../results/agent-eval-2026-12-01-qwen3-small.md) |
| V5 backend checks | Green (358 tests at the time) | — |

No prompt iteration was needed (§4.4 rule not triggered). Implementation matched §4; the only addition was regenerating the footage-eval fixtures (`make_eval_fixtures.py speak` must run outside a sandbox that blocks macOS speech synthesis).
