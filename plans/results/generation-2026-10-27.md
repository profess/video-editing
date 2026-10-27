# Task generation runs — 2026-10-27

3 runs of the generation agent (`gpt-oss`, prompt v1), 232s total. Each submitted task went through the cross-check, the plans/17 gate (2 runs per prompt), and de-duplication; code decided, not the agent.

**Accepted 0/3.**

| Run | Outcome | Task | Tool calls | Kept cases | Bronze | Silver | Gold | Reason |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 4 | error | — | 6 | — | — | — | — | agent stopped without submitting |
| 5 | rejected | Item-Code Extraction with Numeric IDs | 7 | 11/12 | 0.0 | 0.286 | 0.714 | solvable |
| 6 | error | — | 6 | — | — | — | — | agent stopped without submitting |

## Per run

### Run 4 — error

Tools used: get_pool_stats, search_similar_tasks, run_reference, run_reference, submit_task, submit_task


### Run 5 — rejected

Tools used: get_pool_stats, run_reference, test_prompt, test_prompt, test_prompt, submit_task, submit_task

- ❌ **solvable**: gold 0.71 ≥ 0.8
- ✅ **discriminating**: bronze (one-line prompt) 0.00 ≤ 0.5
- ✅ **tiers**: gold−silver +0.43 (≥ 0.2), silver−bronze +0.29 (≥ 0.1)
- ✅ **not_hardcodable**: best constant 0.14 ≤ 0.4
- ✅ **stable**: max run spread 0.00 ≤ 0.1
- ✅ **not_overfit**: gold/hidden overlap 2 chars (< 20), gold on validation 1.00 (≥ 0.7)
- ✅ **fits**: instructions 666 ≤ 1200 and > budget 400; longest bot prompt 387 ≤ 400
- ✅ **not_duplicate**: most similar: Error request IDs from logs (0.59 < 0.9)
- cross-check: {'inputs': 12, 'kept': 11, 'reference_crashed': 0, 'reference_bad_format': 0, 'solver_disagreed': 1}

### Run 6 — error

Tools used: get_pool_stats, run_reference, run_reference, run_reference, run_reference, submit_task


## Caveats

- A handful of runs; the acceptance rate is anecdotal until there are dozens.
- The cross-check catches answer keys the reference code and an independent solver disagree on, not keys both get wrong in the same way (plans/06 known limitation).
