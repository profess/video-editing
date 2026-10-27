# 04 — LLM Provider: NRP Client Wrapper

> **Status 2026-10-27: implemented** (`app/llm.py`, migration `0007`).
> - **What's built:**
>   - Executor, judge, and classifier roles, plus generator and solver (`qwen3`) and embeddings (`qwen3-embedding`, 4096 dimensions; both were probed live on 2026-10-27).
>   - A multi-turn `complete()` with tool calls for the generation agent, and `embed()`.
>   - Every call is logged to `llm_calls` (role, model, latency, tokens, error), tagged with its match or generation run through a ContextVar.
>   - `/api/admin/stats` summarises the last hour by role.
> - **Deviations:**
>   - Calls are buffered in memory and written by the background loop every second, so logging never blocks a call. A crash can lose up to 1s of log rows.
>   - The executor bake-off section below was superseded by the `17` task-bank gate, which measures what matters: separation on this executor.
>   - On 2026-10-27, `qwen3` took 29s for a one-word reply, so generation runs offline only.

Parent: [00-high-level-plan.md](00-high-level-plan.md) (decision D8) · Used by: `01`, `05`, `06`, `08`, `12`

## Facts about NRP (checked 2026-10-26)

- OpenAI-compatible API at `https://ellm.nrp-nautilus.io/v1`, bearer token. Works with the `openai` Python SDK by setting `base_url`.
- Token: request at nrp.ai/llmtoken (institutional login; must be in a namespace with the LLM flag). **Request immediately — M2 blocker.**
- Model status: `main` = supported, `evaluating` = may change or disappear. Build only on `main`.
- Per-token concurrency: `gemma`/`qwen3-small`: 8 · `qwen3`/`gpt-oss`/`qwen3-embedding`: 16. Requests using ≥ 35% of context: 1 concurrent.
- Rate limit: **48,000 output tokens/min per token per model** → HTTP 429 above that.
- Fair use: non-commercial only; NRP asks automated clients to retry with backoff and reduce concurrency when latency rises.
- **No documented JSON/structured-output mode.** Tool calling is supported.
- `service` alias silently falls back across models — **never** use for the executor.

Our whole app uses **one** token, so these limits are shared by every player.

## Model roles

| Role | Model | Settings | Notes |
| --- | --- | --- | --- |
| Executor (runs player prompts) | **`qwen3-small`** (switched from `gemma` after the 2026-10-26 probe — gemma timed out on 5/5 calls) | `chat_template_kwargs.enable_thinking=false`, `temperature=0`, `seed` fixed, `max_tokens` 512 | Same settings for every player, stored per match. Full bake-off still runs (vs `gemma-small` / `gemma` if it recovers) |
| Task generator + cross-check solver | `qwen3` | reasoning default | Different family from executor → cross-check is more independent (D4) |
| Bots / creative-mode judge | `gpt-oss` | | Pinnable version → stable judge |
| Embeddings | `qwen3-embedding` | | Duplicate-task check |

All model names come from env vars so swapping is a config change.

## Module interface (`backend/app/llm.py`)

```python
@dataclass
class LLMResult:
    text: str | None          # None on failure
    error: str | None         # "rate_limited" | "timeout" | "api_error_<code>" | "connection_error" | "empty"
    model: str
    latency_ms: int
    input_tokens: int | None
    output_tokens: int | None

class LLMClient(Protocol):
    async def chat(self, role: Role, system: str, user: str, *, max_tokens: int) -> LLMResult: ...
    async def embed(self, text: str) -> list[float]: ...

def get_llm() -> LLMClient          # FastAPI dependency; overridden in tests
```

`Role` is an enum (`EXECUTOR`, `GENERATOR`, `JUDGE`, `BOT`) that maps to a model + fixed settings. Callers never pass model names or sampling params directly — that keeps executor settings identical for every player.

### Implementations

- `NRPClient` — `openai.AsyncOpenAI(base_url=NRP_BASE_URL, api_key=NRP_API_KEY)`.
- `FakeLLMClient` — returns scripted responses keyed by `(role, user)`; records calls. Used in all unit/API tests and in CI (CI never hits NRP).

## Concurrency & rate limiting

- One `asyncio.Semaphore` **per model**, sized below NRP's cap (gemma: 6 of 8, qwen3/gpt-oss: 12 of 16) to leave headroom for bake-off scripts and teammates' dev servers.
- Process-wide singletons, so all matches share them. With > 1 backend worker this breaks → for M2 run **one** uvicorn worker; a DB/Redis-backed limiter is a later problem (`07`).
- Track output tokens per model in a rolling 60s window; if > 40K, delay new requests (soft limit before NRP's 48K hard limit).

## Retries & timeouts

| Failure | Behavior |
| --- | --- |
| 429 | Exponential backoff with jitter: 1s, 2s, 4s, 8s (max 4 retries), honoring `Retry-After` if present |
| 5xx / connection error | Same backoff, max 3 retries |
| Timeout | 45s per request; counts as a retry |
| 4xx other than 429 | No retry — return error (likely our bug; log it) |
| Empty text response | `error="empty"`, no retry |

After retries are exhausted, return `LLMResult(text=None, error=...)` — **never raise into judging code**. Judging turns per-case errors into score 0 + visible error, and all-errors into `judge_failed` (`01`).

SDK built-in retries disabled (`max_retries=0`) so our policy is the only one.

## Reasoning / thinking control — probed 2026-10-26

Probe: one invoice case, `max_tokens` 400, 5 settings × 3 models (script in scratchpad; to be moved to `backend/scripts/probe_nrp.py`).

| Model | Default (reasoning on) | Reasoning off (`chat_template_kwargs.enable_thinking=false` **or** `reasoning_effort="none"`) | `temperature=0`+`seed` | `response_format=json_object` |
| --- | --- | --- | --- | --- |
| `gemma` | timeout > 60s | timeout | timeout | timeout |
| `qwen3-small` | 5.0s, **all 400 tokens spent on reasoning, empty content** | 0.6–0.7s, 25 tokens, clean JSON | accepted, 0.9s | accepted |
| `gemma-small` | 6.7s, truncated | ~1s, but wraps JSON in ```` ``` ```` fences | accepted | accepted, unfenced |

Findings:
- Reasoning text arrives in a **separate field** (`reasoning_content`/`reasoning`), not in `content` — no `<think>` stripping needed, but keep it as a safety net.
- **Reasoning must be off for the executor**, or outputs are slow and get truncated.
- `temperature=0`, `seed`, and JSON mode are all accepted (contrary to the docs being silent). Use JSON mode for **generator/judge** calls; never for the executor (it would do the player's formatting job for them).
- One `qwen3-small` run picked the decoy order date instead of the invoice date → edge cases do trip the model, a good discrimination sign. That run was without `temperature=0`; determinism still to be measured in the bake-off.
- `gemma` availability is a live risk for any "main" model → executor model must be swappable by config, and matches record which model they used.

## Output parsing helpers

Because there's no JSON mode:
- `extract_json(text) -> dict | None`: for **generator/judge** roles only — strip code fences, take the first balanced `{…}`, `json.loads`, then validate against a Pydantic model. On failure retry once with an appended "Respond with only JSON" message, then fail.
- **Executor output is never cleaned up** — it's scored raw. Getting the executor to emit bare JSON is part of the player's skill.

## Logging & cost

Every call writes `latency_ms`, `input_tokens`, `output_tokens`, `model`, `role`, `error` (per-case in `case_results` for executor calls; a `llm_calls` table later for generator/judge). Feeds the latency + "cost per match" metrics in `14`. (NRP is free, so report tokens instead of dollars.)

## Config (`.env.example`)

```text
NRP_BASE_URL=https://ellm.nrp-nautilus.io/v1
NRP_API_KEY=
LLM_EXECUTOR_MODEL=qwen3-small
LLM_GENERATOR_MODEL=qwen3
LLM_JUDGE_MODEL=gpt-oss
LLM_EMBED_MODEL=qwen3-embedding
LLM_EXECUTOR_CONCURRENCY=6
```

## Executor bake-off (run Tue Oct 27, once the token arrives)

Goal: pick between `gemma` and `qwen3-small` with numbers, not vibes.

1. Use the M2 invoice task (6 hidden cases).
2. Three prompts, written before seeing any results: **lazy** (instructions pasted verbatim), **decent**, **strong** (explicit format, edge-case rules).
3. Run each prompt × each model × **3 repeats**, reasoning off.
4. Record per run: mean score, p50/p95 latency, output tokens.

| Metric | Want |
| --- | --- |
| **Spread** = score(strong) − score(lazy) | Largest — this is the "prompting skill matters" signal |
| **Stability** = max−min score across 3 repeats of the same prompt | ≤ 1 case difference |
| p50 latency | < 5s per call |

Decision rule: pick the model with the larger spread, as long as its stability passes; if both tie, pick lower latency. Save the script as `backend/scripts/bakeoff.py` and the results table in `plans/results/bakeoff-2026-10-27.md` — it becomes the first entry in the evaluation section.

## Tests

- Retry policy: fake transport returns 429, 429, 200 → one success, 3 attempts; 400 → no retry.
- Semaphore: 20 concurrent fake calls with limit 6 → never > 6 in flight.
- `extract_json`: fenced JSON, prose + JSON, invalid JSON, nested braces.
- Think-tag stripping.

## Open questions

- Is `temperature=0` actually deterministic (accepted ≠ honored)? Bake-off measures it.
- Does `gemma` recover? Re-probe before the bake-off.
- Do we need a second token (one for dev, one for deployed app) so dev testing doesn't eat production limits?
