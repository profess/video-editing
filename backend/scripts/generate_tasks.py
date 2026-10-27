"""Live task-generation runs against NRP and the sandbox (plans/06, plans/14 metric: task validity rate).

Run (from backend/, with NRP_API_KEY, DATABASE_URL, and SANDBOX_URL set — e.g. inside the backend container):
  python -m scripts.generate_tasks --count 3 --out ../plans/results/generation-2026-10-27.md
"""

import argparse
import asyncio
import time
from datetime import date

from app.db import SessionLocal
from app.generation import agent
from app.jobs import flush_call_log
from app.llm import get_llm
from app.models import GenerationRun, Task


async def main(count: int, out: str | None) -> None:
    llm = get_llm()
    started = time.perf_counter()
    run_ids = [await agent.generate_one(llm, SessionLocal) for _ in range(count)]
    elapsed = time.perf_counter() - started
    with SessionLocal() as db:
        flush_call_log(db)  # this process has no background loop to write the llm_calls log for it
    with SessionLocal() as db:
        runs = [db.get(GenerationRun, i) for i in run_ids]
        lines = [
            f"# Task generation runs — {date.today().isoformat()}",
            "",
            f"{count} runs of the generation agent (`{runs[0].model}`, prompt {runs[0].prompt_version}), "
            f"{elapsed:.0f}s total. Each submitted task went through the cross-check, the plans/17 gate "
            "(2 runs per prompt), and de-duplication; code decided, not the agent.",
            "",
            f"**Accepted {sum(r.outcome == 'accepted' for r in runs)}/{count}.**",
            "",
            "| Run | Outcome | Task | Tool calls | Kept cases | Bronze | Silver | Gold | Reason |",
            "| --- | --- | --- | --- | --- | --- | --- | --- | --- |",
        ]
        for r in runs:
            task = db.get(Task, r.task_id) if r.task_id else None
            cc, tiers = r.details.get("cross_check", {}), r.details.get("tiers", {})
            kept = f"{cc['kept']}/{cc['inputs']}" if cc else "—"
            lines.append(
                f"| {r.id} | {r.outcome} | {task.title if task else '—'} | {r.tool_calls} | {kept} | "
                + " | ".join(str(tiers.get(k, "—")) for k in ("bronze", "silver", "gold"))
                + f" | {r.reason or ''} |"
            )
        lines += ["", "## Per run", ""]
        for r in runs:
            lines += [f"### Run {r.id} — {r.outcome}", "", f"Tools used: {', '.join(r.details.get('tools', []))}", ""]
            for name, check in r.details.get("checks", {}).items():
                lines.append(f"- {'✅' if check['ok'] else '❌'} **{name}**: {check['detail']}")
            if r.details.get("cross_check"):
                lines.append(f"- cross-check: {r.details['cross_check']}")
            lines.append("")
        lines += [
            "## Caveats",
            "",
            "- A handful of runs; the acceptance rate is anecdotal until there are dozens.",
            "- The cross-check catches answer keys the reference code and an independent solver disagree on, not "
            "keys both get wrong in the same way (plans/06 known limitation).",
        ]
    report = "\n".join(lines) + "\n"
    print(report)
    if out:
        with open(out, "w") as f:
            f.write(report)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--count", type=int, default=3)
    parser.add_argument("--out")
    args = parser.parse_args()
    asyncio.run(main(args.count, args.out))
