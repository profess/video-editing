"""Live gate run over the handwritten ranked task bank (plans/17).

For every task: bronze/silver/gold prompts on the hidden cases (N runs each, production executor settings),
gold on the validation cases, and the best constant output. Writes a markdown report.

Run (from backend/, with NRP_API_KEY set):
  python -m scripts.task_gate --runs 3 --out ../plans/results/task-bank-2026-10-27.md
  python -m scripts.task_gate --tasks pii-redact,sql-filter --runs 1 --dump /tmp/outputs.json
"""

import argparse
import asyncio
import json
import time
from datetime import date

from app.llm import NRPClient, executor_settings
from app.task_bank import TASKS, gate

TIERS = ("bronze", "silver", "gold")


async def run_task(llm, task, runs: int, settings: dict) -> dict:
    tier_jobs = [gate.score_prompt(llm, task.prompts()[t], task.hidden, task.checker, settings, runs) for t in TIERS]
    val_job = gate.score_prompt(llm, task.gold, task.validation, task.checker, settings, 1)
    *tier_results, validation = await asyncio.gather(*tier_jobs, val_job)
    tiers = dict(zip(TIERS, tier_results, strict=True))
    constant = gate.best_constant(task)
    results = gate.checks(task, tiers, constant, validation.mean)
    return {"task": task, "tiers": tiers, "validation": validation, "constant": constant, "checks": results}


def render(rows: list[dict], runs: int, elapsed: float) -> str:
    n_pass = sum(gate.passed(r["checks"]) for r in rows)
    lines = [
        f"# Ranked task bank gate — {date.today().isoformat()}",
        "",
        f"Executor `{executor_settings()['model']}` (temperature 0, seed {executor_settings()['seed']}, "
        f"max_tokens {executor_settings()['max_tokens']}, thinking off). {len(rows)} tasks × 3 prompt tiers × "
        f"10 hidden cases × {runs} run(s), plus gold on 5 validation cases. Runtime {elapsed:.0f}s.",
        "",
        "Every ranked task has a 400-character prompt budget, smaller than its instructions, so they cannot be "
        "pasted (plans/00 D13). Bronze = the one-line prompt a lazy player types; silver = a competent generic "
        "prompt; gold = a targeted prompt written from the instructions and the sample. All three are the bots' "
        "prompts. Scores are mean case scores in [0, 1]; ± is the spread across runs.",
        "",
        f"**{n_pass}/{len(rows)} tasks pass every check.**",
        "",
        "| Task | Checker | Bronze | Silver | Gold | Gold (validation) | Constant | Pass |",
        "| --- | --- | --- | --- | --- | --- | --- | --- |",
    ]
    for r in rows:
        t = r["tiers"]
        cells = [f"{t[k].mean:.2f}" + (f" ±{t[k].spread:.2f}" if t[k].spread else "") for k in TIERS]
        failed = [k for k, (ok, _) in r["checks"].items() if not ok]
        lines.append(
            f"| `{r['task'].slug}` | {r['task'].checker} | "
            + " | ".join(cells)
            + f" | {r['validation'].mean:.2f} | {r['constant']:.2f} | "
            + ("✅" if not failed else "❌ " + ", ".join(failed))
            + " |"
        )
    means = {k: sum(r["tiers"][k].mean for r in rows) / len(rows) for k in TIERS}
    lines += [
        "",
        "Mean over all tasks: " + ", ".join(f"{k} {v:.2f}" for k, v in means.items()) + ".",
        "",
        "## Per task",
        "",
    ]
    for r in rows:
        task, t = r["task"], r["tiers"]
        lines += [f"### `{task.slug}` — {task.title}", ""]
        lines += [f"- {'✅' if ok else '❌'} **{k}**: {detail}" for k, (ok, detail) in r["checks"].items()]
        lines += ["", "| Case | Rule | Bronze | Silver | Gold |", "| --- | --- | --- | --- | --- |"]
        for i, case in enumerate(task.hidden):
            cells = [f"{statistics_mean([run[i] for run in t[k].per_case]):.2f}" for k in TIERS]
            lines.append(f"| {i + 1} | {case.rule or '—'} | " + " | ".join(cells) + " |")
        lines.append("")
    lines += [
        "## Caveats",
        "",
        "- One author wrote the tasks, the cases, and all three prompts in one session, so the gold prompt is "
        "not independent of the hidden cases even though it quotes none of them (the overlap check). The "
        "validation cases are a weak holdout for the same reason.",
        "- Ten cases per task: each score step is 0.1, and one flaky case moves a tier by that much.",
        "- Silver is one person's idea of a competent prompt; real players will spread more widely.",
        "- The executor is not fully deterministic even at temperature 0 with a fixed seed: single cases flip "
        "between runs, which is what the ± spreads show.",
    ]
    return "\n".join(lines) + "\n"


def statistics_mean(xs: list[float]) -> float:
    return sum(xs) / len(xs)


def dump(rows: list[dict], path: str) -> None:
    out = {}
    for r in rows:
        task = r["task"]
        out[task.slug] = {
            tier: [
                {"case": i + 1, "expected": c.expected, "output": r["tiers"][tier].outputs[0][i], "score": s}
                for i, (c, s) in enumerate(zip(task.hidden, r["tiers"][tier].per_case[0], strict=True))
            ]
            for tier in TIERS
        }
        out[task.slug]["validation_gold"] = [
            {"case": i + 1, "expected": c.expected, "output": r["validation"].outputs[0][i], "score": s}
            for i, (c, s) in enumerate(zip(task.validation, r["validation"].per_case[0], strict=True))
        ]
    with open(path, "w") as f:
        json.dump(out, f, indent=1, ensure_ascii=False)


async def main(slugs: list[str] | None, runs: int, out: str | None, dump_path: str | None) -> None:
    tasks = [t for t in TASKS if not slugs or t.slug in slugs]
    llm, settings = NRPClient(), executor_settings()
    started = time.perf_counter()
    rows = await asyncio.gather(*(run_task(llm, t, runs, settings) for t in tasks))
    report = render(list(rows), runs, time.perf_counter() - started)
    print(report)
    if out:
        with open(out, "w") as f:
            f.write(report)
        print(f"wrote {out}")
    if dump_path:
        dump(list(rows), dump_path)
        print(f"dumped outputs to {dump_path}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--tasks", help="comma-separated slugs (default: all)")
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--out")
    parser.add_argument("--dump", help="write first-run outputs as JSON for inspection")
    args = parser.parse_args()
    asyncio.run(main(args.tasks.split(",") if args.tasks else None, args.runs, args.out, args.dump))
