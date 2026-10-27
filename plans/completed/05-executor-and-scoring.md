# 05 — Executor & Scoring (ranked mode)

Parent: [00](00-high-level-plan.md) decisions D2, D3 · Uses: [04 LLM client](04-llm-provider-nrp.md) · Called by: [07 match lifecycle](07-match-lifecycle.md)

> **Status 2026-10-27: two-player winner implemented** (`app/scoring.py`, migration `0003` adds `matches.decided_by`).
> - **What's built:** accuracy first, then the shorter prompt if it is at least 5% shorter (measured against the longer prompt), otherwise a draw. A case that errored for both players is left out of both averages. Results show both scores, why the match was decided, and the opponent's score on each case.
> - **Deviations:**
>   - The shared-failure exclusion only applies when there are two or more players. Solo practice keeps "an errored case scores 0", as the error table says.
>   - The per-case badge shows partial credit (for example 75%) instead of "fail", for the `json_fields` checker (`17`).
>   - The `OPEN` on the 5% threshold stays open until there is data from real matches.

## What "running a prompt" means

For each player and each **active hidden** case of the task:

```text
messages = [
  {"role": "system", "content": <player prompt>},
  {"role": "user",   "content": <case input>},
]
→ llm.chat(Role.EXECUTOR, ...)  # fixed model + settings, frozen on the match row
→ raw text output
→ checker(raw output, expected) → score ∈ [0, 1]
```

- Player prompt = system message; case input = user message. (`OPEN` in 00 → **decided for POC**; a `{input}` template mode can come later.)
- The executor never sees expected outputs, other cases, the opponent's prompt, or task metadata.
- Output is scored **raw** — no fence stripping, no trimming beyond what the checker defines. Formatting discipline is part of the skill.
- Executor settings (`model`, `max_tokens`, reasoning flag, temperature if supported) are copied onto `matches.executor_settings` at match start, and judging reads them from there, so a config change mid-match can't affect fairness.

## Checkers

| Checker | Score rule | Typical task |
| --- | --- | --- |
| `exact` | `output.strip() == expected.strip()` | single-token answers |
| `normalized` | casefold + collapse whitespace + strip | labels, short strings |
| `json_equal` | `json.loads(output) == json.loads(expected)`; parse error → 0 | extraction |
| `numeric` | parse first number; `abs(a−b) ≤ tol` (`checker_args.tol`) | math/reasoning |
| `regex` | `re.fullmatch(pattern, output.strip())` | format tasks |
| `json_fields` *(built)* | fraction of expected keys whose values match; invalid JSON → 0 (`17`) | extraction with partial credit |
| `final_answer` *(built)* | last line `^ANSWER: (.+)$`, normalized compare; reasoning above it allowed (`17`) | reasoning tasks |
| `sql_result` *(built; expected = reference query)* | run output as one `SELECT` on a fixed in-memory SQLite fixture (read-only authorizer, 1s timeout, 200 rows), compare result rows (`17`) | text-to-SQL |
| `unit_tests` | executor output is code; run in sandbox (`06`) against tests; score = passed/total | code tasks (post-M3, optional) |

Checkers are pure functions with no I/O (except `unit_tests`, which calls the sandbox). Each has table-driven tests.

~~`OPEN`: partial credit for `json_equal`?~~ **Resolved (`17`): yes**, as a separate `json_fields` checker; `json_equal` stays all-or-nothing for tasks where a half-right object is worthless.

## Aggregation & winner

```text
accuracy(player) = mean(case scores)            # errors count as 0
winner:
  if |acc1 − acc2| > 1e-9          → higher accuracy wins
  elif prompt_chars differ by ≥ 5% → shorter prompt wins   (D3 tiebreak)
  else                             → draw
```

The 5% threshold stops 1-character golf from deciding matches. `OPEN`: confirm threshold after seeing real matches.

## Error handling

| Situation | Result |
| --- | --- |
| One case's LLM call fails after retries (`04`) | Case score 0, `error` stored and shown |
| **Same** case fails for both players | Case excluded from both players' averages (it's our failure, not theirs) |
| ≥ 50% of cases fail for either player | Match → `judge_failed`, no rating change, user sees "infrastructure error, match voided" |
| Player submitted nothing by deadline | Forfeit (`07`) — no executor calls |

The "exclude when both fail" rule matters because NRP outages are shared; without it, a flaky case punishes whoever happened to hit it.

## Concurrency

All executor calls for a match are dispatched together via `asyncio.gather`, bounded by the per-model semaphore in `04`. For a 6-case task: 12 calls, ≤ 6 in flight → ~2 rounds of latency.

## Determinism & fairness

- Both players are run under the same settings and as close in time as possible (interleaved, not player 1 then player 2), so a model slowdown or behavior drift hits both equally.
- If the bake-off shows the executor is not stable at the chosen settings, **run each case 3× and take the majority score** for ranked matches (3× cost) — decide from bake-off data.

## Ghost opponents

A ghost's prompt is **re-run** on the current executor rather than reusing its stored scores, so both sides face the same model state. Cost: same as a human match. (Alternative if limits are tight: reuse stored results when `executor_settings` match exactly.)

## Interface

```python
async def judge_match(match_id: int) -> None
    # loads match + players + active hidden cases, runs executor, writes case_results,
    # computes final scores + winner, transitions status, calls rating service (09).
    # Idempotent: existing case_results rows are skipped (UNIQUE constraint in 02).
```

## Tests

- Each checker: correct, wrong, malformed, whitespace edge cases.
- Aggregation: clear win, accuracy tie → shorter wins, within 5% → draw.
- Both-fail case excluded; ≥ 50% failures → `judge_failed`.
- Idempotency: running `judge_match` twice produces no duplicate rows and the same result.
- Executor never receives expected outputs (assert on `FakeLLMClient` recorded calls).
