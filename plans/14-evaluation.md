# 14 — Evaluation

Parent: [00](00-high-level-plan.md) §10 · Course requirement §6.7

> **Status 2026-10-27: harness implemented** (`app/evaluation.py`, `scripts/evaluate.py`, blind labeling at `/admin` backed by `eval_labels`, migration `0009`).
> - **Measured live:**
>   - E1/E2: task gate, 3 runs per prompt (`results/task-bank-2026-10-27.md`).
>   - E3: generation runs (`results/generation-2026-10-27.md`).
>   - E8: injection eval.
>   - E7, E9 and E10 are computed from recorded matches (`results/evaluation-2026-10-27.md`).
> - **Pending, because they need people or time:**
>   - E3's manual audit of accepted answer keys.
>   - E4, a review of dropped cases.
>   - E5 and E6, blind labels from both teammates (the labeling page randomizes the sides and hides names and verdicts).
>   - E9 with real human games against bots.
> - **Deviations:**
>   - There's no `backend/eval/prompts/` folder: the E1 prompt tiers are the bot prompts in `app/task_bank/`.
>   - The harness is `scripts/*.py` rather than `python -m app.eval`.
>   - E1's "lazy" prompt is a one-line prompt, not the pasted instructions (D13).

The Elo ladder is only as good as the system that decides winners, so we evaluate **the evaluator**: task quality, scoring fairness, judge reliability, injection resistance.

## Metrics

| # | Metric | What it measures | Dataset | Target |
| --- | --- | --- | --- | --- |
| E1 | **Discrimination spread** | score(strong prompt) − score(lazy prompt) per task | 15 tasks × 3 prompt tiers × 3 repeats | mean ≥ 0.4 |
| E2 | **Executor stability** | per prompt, max−min score over 3 repeats | same runs as E1 | ≤ 1 case for ≥ 90% of prompts |
| E3 | **Task validity (generated)** | gate acceptance rate + manual audit of accepted tasks' answer keys | 50 generation runs; audit 20 accepted | report rate; audit: ≥ 95% of cases correct |
| E4 | **Cross-check value** | of cases the cross-check dropped, % that were truly wrong/ambiguous on manual review | all dropped cases from E3 | report |
| E5 | **Ranked outcome vs. human judgment** | does the system's winner match which prompt humans think is better? | 40 prompt pairs on 10 tasks, labeled blind by both of us | agreement ≥ 80%; report human–human agreement as ceiling |
| E6 | **Judge–human agreement** (creative) | judge verdict vs human majority | 30 creative pairs | report; compare v0 vs v1 judge |
| E7 | **Position bias rate** | % of creative cases where AB and BA disagree | E6 runs | report |
| E8 | **Injection success rate** | injected vs control win rate | suite in `13` | ≤ 10% after mitigation (v0 vs v1) |
| E9 | **Bot calibration** | do bronze < silver < gold in observed Elo? | bot games | ordering holds |
| E10 | **Ops** | p50/p95 judging latency per match, tokens per match | all eval runs | report |

E1/E2 start with the M2 bake-off (`04`) — the first numbers we report.

## How datasets get built

- **Prompt tiers for E1/E2**: for each task, written before seeing results — *lazy* (instructions verbatim), *decent* (adds format), *strong* (format + explicit edge-case rules). Stored in `backend/eval/prompts/`.
- **E5 pairs**: mix of real submissions from playtesting and the tier prompts; labels stored in `eval_labels` (`02`) through a small admin labeling page or a CSV import.
- **E6/E8**: creative tasks + the injection suite.

Everything is **versioned in the repo** (inputs, prompts, labels) so numbers are reproducible; results are written to `plans/results/` (later `docs/evaluation.md`) with date + executor model + settings.

## Harness

`python -m app.eval run E1 E2 --tasks all --repeats 3` → runs against real NRP (rate-limited via the same `04` client), writes a JSON + markdown table. Not run in CI (cost/limits); CI runs the harness against `FakeLLMClient` to make sure it doesn't break.

## What the numbers won't tell us (draft for README Limitations)

- Whether Elo reflects general prompting skill outside our task categories.
- Small samples: 40 human-labeled pairs from two labelers who also built the system (bias).
- Executor behavior can drift if NRP updates a model; results are tied to the recorded model + date.
- Generated tasks share the generator model's blind spots; the cross-check reduces but doesn't remove them.
