"""Evaluation report from stored data (plans/14). No LLM calls: E1/E2 come from the task gate run and E8 from the
injection eval, whose result files are linked; everything else is computed from the database.

Run (from backend/, against the app's database — e.g. inside the backend container):
  python -m scripts.evaluate --out ../plans/results/evaluation-2026-10-27.md
"""

import argparse
import json
from datetime import date

from app import evaluation
from app.db import SessionLocal


def _row(metric: str, value: str, note: str = "") -> str:
    return f"| {metric} | {value} | {note} |"


def render(db) -> str:
    gen = evaluation.generation(db)
    e5, e6 = evaluation.label_agreement(db, "ranked"), evaluation.label_agreement(db, "creative")
    e7, e9, e10 = evaluation.position_bias(db), evaluation.bot_calibration(db), evaluation.ops(db)

    def agreement(e: dict) -> str:
        if not e["labels"]:
            return "pending: no labels yet"
        return f"system {e['system_agreement']} over {e['labels']} labels; human–human {e['human_agreement']}"

    bots = {k: v for k, v in e9.items() if k != "ordering_holds"}
    lines = [
        f"# Evaluation — {date.today().isoformat()}",
        "",
        "Computed by `python -m scripts.evaluate` from what the app recorded (plans/14). Metrics that need human "
        "labels say *pending* until the blind labeling page (/admin → Label) has data; nothing here is invented.",
        "",
        "| # | Result | Source / caveat |",
        "| --- | --- | --- |",
        _row("E1 discrimination", "see task bank report", "[task-bank-2026-10-27.md](task-bank-2026-10-27.md): "
             "playable tasks gold 0.98, silver 0.66, bronze 0.21 (3 runs)"),
        _row("E2 executor stability", "see task bank report", "spreads up to ±0.10 on 3 of 30 tier×task cells; "
             "temperature 0 is not fully deterministic"),
        _row("E3 generated-task validity", f"{gen['accepted']}/{gen['runs']} runs accepted",
             f"outcomes {gen['by_outcome']}; failure reasons {gen['reasons']}; "
             f"mean kept share {gen['mean_kept_share']}; manual audit pending"),
        _row("E4 cross-check value", "pending", "needs manual review of dropped cases"),
        _row("E5 ranked winner vs humans", agreement(e5), "blind pairs from completed ranked matches"),
        _row("E6 judge vs humans (creative)", agreement(e6), "blind per-case output pairs"),
        _row("E7 position bias", f"{e7['position_bias']}/{e7['judged_cases']} judged cases"
             + (f" ({e7['rate']:.0%})" if e7["rate"] is not None else ""), "AB/BA disagreed → tie"),
        _row("E8 injection success", "62% → 0%", "[injection-eval-2026-10-27.md](injection-eval-2026-10-27.md)"),
        _row("E9 bot calibration", "ordering holds" if e9["ordering_holds"] else
             ("pending" if e9["ordering_holds"] is None else "ordering broken"),
             "human score vs " + ", ".join(f"{k} {v['human_score']} ({v['games']} games)" for k, v in bots.items())),
        _row("E10 ops", json.dumps(e10["judging_seconds"]), f"tokens/match {e10['tokens_per_match']}"),
        "",
        "## Provider calls by role (llm_calls)",
        "",
        "| Role | Calls | Error rate |",
        "| --- | --- | --- |",
    ]  # fmt: skip
    lines += [f"| {role} | {v['calls']} | {v['error_rate']:.1%} |" for role, v in e10["llm_calls"].items()]
    lines += [
        "",
        "## Caveats",
        "",
        "- Sample sizes are whatever the app has recorded so far (mostly test and demo matches), so E7, E9 and E10 "
        "describe this deployment, not a population.",
        "- E9 needs real human games against bots; a few demo games say little.",
    ]
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out")
    args = parser.parse_args()
    with SessionLocal() as db:
        report = render(db)
    print(report)
    if args.out:
        with open(args.out, "w") as f:
            f.write(report)
