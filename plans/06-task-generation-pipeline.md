# 06 — Task Generation Pipeline

Parent: [00](00-high-level-plan.md) decisions D2, D4 · Uses: [04](04-llm-provider-nrp.md), [05](05-executor-and-scoring.md) · Schema: [02](02-database-schema.md)

> **Status 2026-10-27: implemented** (`app/generation/`, `sandbox/`, migration `0008`, admin `POST /api/admin/generate` and `GET /api/admin/generation-runs`, `scripts/generate_tasks.py`).
> - **Agent:** a tool-calling loop on `gpt-oss` with the 6 tools, at most 12 calls. The agent writes the spec; `submit_task` hands it to code, which:
>   1. runs the reference solution in the sandbox;
>   2. compares it with an independent solver (≥ 10 agreeing cases needed);
>   3. applies the `17` three-tier gate with the 400-character budget (D13);
>   4. checks duplicates with MariaDB `VEC_DISTANCE_COSINE` (< 0.90);
>   5. saves the task as valid, with bot prompts, or as rejected with its reason.
> - **Sandbox:** isolation verified live (see `13` T7).
> - **Live results:**
>   - Prompt v1 (`results/generation-2026-10-27.md`): 0/3 accepted. One task failed only `solvable` (gold 0.71 vs 0.8). The other two runs got "invalid spec" back and then answered in prose instead of resubmitting.
>   - Prompt v2 fixes that loop failure: `results/generation-2026-10-27-v2.md`.
> - **Deviations:**
>   - The generator and solver run on `gpt-oss`, not `qwen3`, which was too slow (D8).
>   - The gate is the `17` three-tier gate, not the strong/lazy pair above, and it adds the budget.
>   - 12–16 inputs, not 10, so that ≥ 10 can survive the cross-check.
>   - The sandbox talks internal HTTP over a no-internet Docker network.
>   - The pool isn't topped up automatically yet. Generation is started by an admin or the script, because unattended runs would spend NRP capacity during matches.
> - **Not yet:**
>   - The automatic top-up worker.
>   - Pausing while matches are judging.
>   - The manual audit of accepted tasks (`14` E3).

Runs **offline in the background**, never during a match. Fills a pool of validated ranked tasks. This is the project's main agentic component and where the §6.5 tools live.

## Pipeline

```text
1. Plan       agent picks a category + difficulty that the pool is short on
2. Draft      agent writes: title, player instructions, reference_solution (Python), 10 inputs
3. Compute    run reference_solution on each input in sandbox → expected outputs (source B)
4. Solve      independent solver call sees only instructions + input → its answer (source A)
5. Compare    per case: checker(solver_answer, computed_expected) == 1 ? keep : drop
6. Gate       structural + solvability + discrimination + similarity checks
7. Save       status=valid (or rejected + reason), all steps logged in generation_runs
```

## Agent and tools

The generator is a tool-calling loop on `qwen3` (tool calling is supported per NRP docs). Max 12 tool calls per run.

| Tool | Does | Why meaningful (§6.5) |
| --- | --- | --- |
| `get_pool_stats()` | Counts valid tasks by category × difficulty | Reads live DB state to decide what to generate |
| `search_similar_tasks(text)` | Embeds text with `qwen3-embedding`, MariaDB `VEC_DISTANCE_COSINE` nearest neighbours over the `VECTOR INDEX` | Prevents duplicates; can't be replaced by prompt context |
| `run_reference(code, inputs)` | Executes Python in the sandbox, returns outputs/errors | Computation the model can't do reliably in its head |
| `solve_independently(instructions, input)` | Separate LLM call with no access to the code | Independent second answer source |
| `test_prompt(prompt, inputs)` | Runs a prompt through the **executor** and scores it | Measures solvability/discrimination against the real game model |
| `submit_task(spec)` | Validates + persists the task with status | Changes system state |

The agent writes the spec and calls tools; **the gate decisions in step 6 are made by code, not by the agent** — the agent can't approve its own task.

## Task spec (validated with Pydantic before anything runs)

```json
{
  "title": "...",
  "category": "extraction|classification|transformation|reasoning",
  "difficulty": 1-5,
  "instructions": "what the player sees (≤ 1200 chars)",
  "checker": "json_equal|normalized|exact|numeric|regex",
  "checker_args": {},
  "reference_solution": "def solve(input: str) -> str: ...",
  "inputs": ["...", "..."],                // 10 items; ≥ 4 must be tagged edge cases
  "edge_case_notes": ["why input 3 is tricky", ...]
}
```

## Sandbox for reference solutions

Generated code is untrusted (written by an LLM that saw no player input, but still untrusted).

- Separate `sandbox` container in compose: `python:3.12-slim`, no network (`network_mode: none`), read-only filesystem except `/tmp`, non-root user, `--pids-limit`, 256MB memory, 5s CPU timeout per input.
- Backend talks to it over a Unix socket or a tiny internal HTTP API on an internal-only network (`OPEN`: pick one; recommend internal HTTP for simplicity).
- Only stdlib allowed (`json`, `re`, `datetime`, `math`); imports checked with an AST allowlist before running.
- Output must be a `str` ≤ 2KB.

## Cross-check (D4)

For each input, compare **B** (reference code output) vs **A** (independent solver answer) with the task's checker.

| Outcome | Action |
| --- | --- |
| Agree | Case kept (`status=active`) |
| Disagree | Case `dropped`, `drop_reason` = both answers |
| Reference code crashed on input | Case dropped |
| Solver call failed | Retry once, then drop |

Task needs **≥ 6 active cases** of 10, otherwise rejected (`too_many_disagreements`). One active non-edge case becomes the visible sample; the rest are hidden.

Known limitation: if both sources share the same misunderstanding of ambiguous instructions, a wrong answer survives. Mitigation: manual audit of 20 accepted tasks (`14`).

## Gate (all must pass)

| Check | Rule | Reject reason |
| --- | --- | --- |
| Schema | Pydantic valid, instructions ≤ 1200 chars | `schema` |
| Enough cases | ≥ 6 active after cross-check | `too_many_disagreements` |
| Solvable | Agent-written **strong prompt** scores ≥ 0.8 on hidden cases | `unsolvable` |
| Discriminating | **Lazy prompt** (instructions pasted verbatim) scores ≤ 0.6 | `too_easy` |
| Not duplicate | Cosine similarity to every valid task < 0.90 | `duplicate` |
| Not trivially hardcodable | No single constant output scores > 0.3 | `degenerate` |

Thresholds are starting values; tune them from pool data and report the acceptance rate.

## Scheduling

- A background worker (`asyncio` task started with the app for the POC; separate worker container later) keeps ≥ 5 valid tasks per category.
- Uses the **generator/solver** semaphores, not the executor's — but `test_prompt` uses the executor, so generation pauses while > N matches are judging (matches take priority).
- Admin endpoint `POST /api/admin/generate?count=n` for manual runs; `GET /api/admin/generation-runs` to inspect rejects.

## Handwritten tasks

> The concrete handwritten bank, its three-tier gate (bronze/silver/gold, which adds a **tier-spread** check to the table above), and the gate script live in [`17`](17-ranked-task-bank.md). The gate code (`app/task_bank/gate.py`) is shared with this pipeline. **Lesson from `17`:** a generated task must also define a prompt budget below its instructions (D13), otherwise pasting the instructions solves it.


Until the pipeline works, the pool is 10–15 handwritten tasks (`source=handwritten`) whose expected outputs are written by hand and run through the **same gate** (solvable / discriminating) — this also tests the gate itself.

## Tests

- Spec validation rejects missing fields / oversized instructions.
- Cross-check with fake solver: agree/disagree/crash paths → correct case statuses.
- Gate: each reject reason triggered by a constructed fake scenario.
- Sandbox: network call fails, infinite loop times out, disallowed import rejected, huge output truncated/rejected.
- Agent cannot set `status=valid` directly (`submit_task` ignores status field).
