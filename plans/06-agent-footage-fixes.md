# 06: Agent footage fixes (vision gate, silences, fillers)

Status: **designed, not implemented** (2026-11-12). Backend only. A follow-up to [03](03-sprint-3-footage-index.md) §7. Rows marked *(rec.)* in §5 are recommendations the user has not confirmed yet.

Read first: [backend/AGENTS.md](../backend/AGENTS.md); `backend/app/agent/AGENTS.md`; `backend/app/media/analysis/AGENTS.md`; `backend/scripts/AGENTS.md`.

## 1. Problem

Three problems came out of the sprint 3 footage evaluation ([results](results/footage-eval-2026-11-12-gemma4-12b.md)):

1. **Live bug.** The configured agent model, `qwen3-small`, is text-only. The agent job still gives it `view_frames` and a frame source, and the prompt tells it to look at frames. If it calls `view_frames`, the loop sends images, and the request fails with an LLM error. That can happen on any project with indexed footage.
2. **F1 "Cut all the silences" (0/5).** The agent cut the gaps between SAID lines instead of the SILENCE ranges. Whisper's word timing for the filler after the first pause starts about 400 ms early (it absorbs part of the pause), so about 400 ms of that pause remained.
3. **F2 "Remove the ums and uhs" (0/5).** Whisper wrote "Uh." as "Ah,", so `find_in_transcript("uh")` found nothing. Fillers are also easy for Whisper to drop entirely.

## 2. Technical plan

**A. Gate vision on an explicit setting.** Add `LLM_AGENT_VISION` (default `false`). When it is false:
- the agent job builds its perception context **without a frame source**;
- `view_frames` is **left out of the tool list**;
- the prompt's "seeing" rules are the **no-vision** variant: use SHOT captions for visual requests, and state the assumption made.

No image message can be produced, so the bug cannot happen. Set it to `true` together with `LLM_AGENT_MODEL` when switching to a vision model.

**B. Silences come from SILENCE ranges.** Add a prompt rule: "To cut silences, pass the SILENCE ranges to one remove_ranges call exactly as listed. Never cut the gaps between SAID lines: word timings around pauses are imprecise." A `get_silences(start_ms, end_ms, min_ms)` perception tool makes silences available when the log is truncated for length, and lets the agent filter short pauses.

**C. Fillers get a dedicated tool and better transcription.**
- **`find_fillers()` perception tool** (no params) returns every filler word on the timeline, with exact times. A filler is a word whose normalized text is in `FILLER_WORDS = {um, umm, uh, uhh, uhm, ah, ahh, er, erm, hm, hmm, mm, mmm, mhm}`. Deterministic, one call, independent of how Whisper spelled it.
- **Prompt rule:** "To remove filler words, call find_fillers and cut the ranges it returns with one remove_ranges call." By default all of them are removed; the request can narrow it (e.g. "only the ums").
- **Whisper keeps fillers:** pass an `initial_prompt` written with disfluencies, `"Umm, let me think, uh, like, hmm... okay, so, er, here's what I mean."`. This is a known way to stop Whisper cleaning up "um"/"uh". Bump `transcript.VERSION` to 2. Existing assets keep their v1 transcript until re-analyzed (open decision B7: manual), with `POST /assets/{id}/analyze {"layers": ["transcript"]}`.

## 3. Alternatives

| Alternative | Why it lost |
|---|---|
| Infer vision support from the model name (a list in code) | Model names and NRP aliases change. An explicit setting next to `LLM_AGENT_MODEL` is clearer and testable. |
| Probe the model for image support at startup | A network call at startup and a flaky signal. Configuration is enough. |
| Fix silences by padding SAID timings | Treats the symptom. The SILENCE layer already has the right answer. |
| Only a prompt rule for fillers (list the spellings) | Small models skip spellings or call `find_in_transcript` 14 times. One tool is reliable. |
| Use word-level confidence or a filler classifier | Overkill for now. Whisper with the disfluent prompt plus a word list covers the evaluation. |

## 4. Detailed implementation

### 4.1 Vision gate

| File | Change |
|---|---|
| `app/config.py` | `llm_agent_vision: bool = False`. |
| `.env.example` | `LLM_AGENT_VISION=false`, with a comment: "true only if LLM_AGENT_MODEL accepts images (enables view_frames)". |
| `app/jobs/handlers.py` (`run_agent_job`) | `frames=FfmpegFrameSource(...) if settings.llm_agent_vision else None`, and `view_calls_left=settings.agent_max_view_calls if settings.llm_agent_vision else 0`. |
| `app/agent/tools.py` | `tool_definitions(vision: bool = True)` leaves out the perception tools whose spec has `needs_vision=True`. |
| `app/agent/perception.py` | `PerceptionSpec` gains `needs_vision: bool = False`; `view_frames` sets it to `True`. |
| `app/agent/loop.py` | `vision = perception.frames is not None`; `tool_definitions(vision)`; the system prompt fills a new `{seeing}` placeholder with `SEEING_WITH_FRAMES` or `SEEING_WITHOUT_FRAMES`. `_Session.execute` treats a vision tool called without vision as `unknown_tool`, which is defense in depth. |
| `app/agent/prompts/system_v2.md` | Edited in place (unreleased). The two `view_frames` bullets move into the `{seeing}` placeholder. |

Prompt variants, as module constants in `loop.py`, so tests can assert them:
- **`SEEING_WITH_FRAMES`:** the current two bullets (find the SHOT, then `view_frames` until frames are at most 500 ms apart; frames have no text overlays).
- **`SEEING_WITHOUT_FRAMES`:** "You cannot look at frames. For visual requests, use the SHOT captions; if they are not specific enough, make your best guess and say exactly what you assumed."

### 4.2 Silences

| File | Change |
|---|---|
| `app/agent/perception.py` | New `get_silences`. Params: `start_ms` / `end_ms` (both optional; defaults to the whole timeline), `min_ms: int = 500`. Returns `{"silences": [{start_ms, end_ms}], "pending": [...]?}` from `map_to_timeline(...).silences` with `end − start ≥ min_ms`, plus the same pending/no-audio notes as `get_transcript`. |
| `system_v2.md` | Under "Seeing the footage": "To cut silences, pass the SILENCE ranges (from the log or get_silences) to one remove_ranges call, exactly as given. Never cut the gaps between SAID lines: word timings around pauses are imprecise." |

### 4.3 Fillers

| File | Change |
|---|---|
| `app/agent/perception.py` | `FILLER_WORDS: frozenset[str]` (the list in §2.C), and the new tool `find_fillers` (no params). It returns `{"fillers": [{start_ms, end_ms, text}], "total": n}` for every timeline word whose `normalize_tokens(word.text)` is exactly one token in `FILLER_WORDS`, plus the pending/no-audio notes. |
| `system_v2.md` | "To remove filler words (um, uh, ah, er, hmm…), call find_fillers and cut the ranges it returns with one remove_ranges call." |
| `app/media/analysis/transcript.py` | `INITIAL_PROMPT = "Umm, let me think, uh, like, hmm... okay, so, er, here's what I mean."`, passed as `initial_prompt=INITIAL_PROMPT` to `model.transcribe(...)`; `VERSION = 2`. |

### 4.4 Evaluation

| File | Change |
|---|---|
| `scripts/eval_footage.py` | `--vision / --no-vision`, defaulting to `settings.llm_agent_vision`. Without vision, there are no frames, `view_calls_left = 0`, and the report's title says "(no vision)". The transcript cache is rebuilt automatically, because its `VERSION` changed. |

Runs, with reports in `plans/results/`:
1. `qwen3-small --no-vision`: the model that serves users today.
2. `gemma4-12b --vision`: to see whether F1 and F2 now pass with vision on.
3. `eval_agent.py --model qwen3-small`: the text regression.

### 4.5 Tests

| Where | Test |
|---|---|
| `tests/unit/test_perception.py` | `find_fillers`: a table over the DSL index `said(..., "Um okay so ah hello Hmm.")` → um, ah, hmm with timeline times. "umbrella" and "ahead" are not fillers. Fillers inside a clip that was cut away are not returned. |
| `tests/unit/test_perception.py` | `get_silences`: `min_ms` filters short ones; the range limits them; pending transcript/silences give a note. |
| `tests/unit/test_agent_loop.py` | `tool_definitions(vision=False)` has no `view_frames` but has `get_silences` and `find_fillers`. Without frames, the prompt contains `SEEING_WITHOUT_FRAMES` and not "view_frames". A scripted `view_frames` call without vision returns `unknown_tool` and no user image message is appended. |
| `tests/integration/test_api_analysis.py` | The agent job with default settings (vision off): the first request's tool list (`harness.llm.requests` records messages only, so assert on the system prompt) mentions no `view_frames`. A scripted `find_fillers` + `remove_ranges` cuts the "um" from a DB-written transcript. |
| `tests/unit/test_analysis_parsers.py` | `transcript.VERSION == 2` and `INITIAL_PROMPT` contains "um"/"uh". This guards the agreed behavior, not Whisper. |

`FakeLLMClient` records messages but not tools. Add `tools_requests: list[list[ToolDef]]` to it so tests can assert the offered tools (one line in `complete`).

### 4.6 Docs (same change)

- `backend/app/agent/AGENTS.md`: the vision gate (`needs_vision`, `{seeing}`), the new tools, and the gotcha "never offer image tools to a text-only model".
- `backend/app/media/analysis/AGENTS.md`: the initial prompt and VERSION 2.
- `backend/AGENTS.md`: the Model section gets `LLM_AGENT_VISION`; the perception tools table gets `get_silences` and `find_fillers`.
- `backend/scripts/AGENTS.md`: `--vision/--no-vision`.
- `plans/03` §7: link to this plan and its results.

### 4.7 Acceptance criteria

- **V1.** With default settings, no agent request ever contains an image, `view_frames` is not offered, and the prompt does not mention it. Covered by unit and integration tests.
- **V2.** Footage evaluation with `qwen3-small --no-vision`: F1, F2, F3 at least 4/5 each. F6 is reported (expected to pass). F4 and F5 are reported, not gated: they need vision or captions.
- **V3.** Footage evaluation with `gemma4-12b --vision`: F1, F2, F3 at least 4/5. F5 remains a known gap (plan 03 §7).
- **V4.** `eval_agent.py --model qwen3-small` still passes (at least 4/5 per case).
- **V5.** Backend `make test lint typecheck` is green.

## 5. Decisions

| # | Decision | Choice | Source |
|---|---|---|---|
| F-a | How vision support is known | Explicit `LLM_AGENT_VISION` setting, default `false` | *(rec.)* |
| F-b | Visual requests without vision | Use SHOT captions, best guess, state the assumption | *(rec.)* |
| F-c | Silences | Prompt rule + `get_silences` tool | *(rec.)* |
| F-d | Fillers | `find_fillers` tool with a fixed word list; removes all fillers by default | *(rec.)* |
| F-e | Whisper | `initial_prompt` with disfluencies, transcript `VERSION` 2; old assets re-analyzed manually | *(rec.)* |
| F-f | Prompt file | Edit `system_v2.md` in place (unreleased) | *(rec.)* |
