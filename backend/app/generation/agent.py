"""The task-generation agent (plans/06): a tool-calling loop on the generator model, at most 12 tool calls.

Its tools read live state (pool stats, similar tasks via embeddings), compute (the sandbox), and test against the
real executor; submit_task hands the draft to the pipeline, which decides. The agent can't mark anything valid.
"""

import json
import logging
from collections import Counter
from collections.abc import Awaitable, Callable

from pydantic import ValidationError
from sqlalchemy import select
from sqlalchemy.orm import sessionmaker

from app import checkers
from app.config import settings
from app.db import utcnow
from app.generation import pipeline, sandbox_client
from app.generation.spec import PROMPT_BUDGET, GeneratedSpec
from app.llm import LLMClient, Role, call_context, executor_settings, generator_settings, solver_settings
from app.models import GenerationRun, Task

log = logging.getLogger(__name__)
# v2 (2026-10-27): v1 runs 4 and 6 got "invalid spec" back and then answered in prose instead of resubmitting.
PROMPT_VERSION = "v2"

SYSTEM = f"""\
You design one new ranked task for a prompt-engineering game. Players write a system prompt of at most \
{PROMPT_BUDGET} characters; the executor model (qwen3-small, no reasoning, temperature 0) runs it on hidden \
inputs; a deterministic checker scores the raw output.

A good task separates prompts: a lazy one-line prompt scores <= 0.5, a competent generic prompt around 0.5-0.7, \
and a targeted prompt >= 0.8. What we measured on this model (plans/17):
- It already handles dates, sentiment, sarcasm, injection attempts, unit prices and common invoice fields by \
default, so tasks built on those don't separate anyone.
- Tasks separate when the instructions state conventions the model does NOT follow by default: e.g. "unit is \
only the identifier (Apt 4B -> 4B)", "2-letter codes, country US", "each id once", exact schema/column names, \
singular lowercase keys, a priority order between labels, a counter-intuitive but stated rule.
- The instructions must be longer than {PROMPT_BUDGET} characters (players can't paste them) and at most 1200. \
Number the rules R1, R2, ... Every hidden case must be decided by a stated rule.

Deliverable (submit_task): title, category (extraction|classification|transformation|reasoning), difficulty \
1-5, instructions, checker (json_fields = per-key partial credit on a JSON object; json_equal; exact; \
normalized; final_answer = last line "ANSWER: x"), reference_solution = Python `def solve(input: str) -> str` \
using only json, re, datetime, math, string, collections, itertools, functools, decimal, fractions, statistics, \
calendar, unicodedata (no I/O), 12-16 distinct inputs (at least half are edge cases), edge_case_notes, and three \
prompts of at most {PROMPT_BUDGET} characters: bronze (a lazy one-liner), silver (competent but generic), gold \
(targets the rules the model gets wrong).

Work in this order, using few tool calls: get_pool_stats, draft, search_similar_tasks, run_reference on your \
inputs (fix the code until every output is right), test_prompt with bronze and gold on a few inputs to confirm \
the gap, then submit_task. You have at most {settings.generation_max_tool_calls} tool calls."""


def _fn(name: str, description: str, properties: dict, required: list[str]) -> dict:
    schema = {"type": "object", "properties": properties, "required": required}
    return {"type": "function", "function": {"name": name, "description": description, "parameters": schema}}


_STR = {"type": "string"}
_STRS = {"type": "array", "items": _STR}
TOOLS = [
    _fn("get_pool_stats", "Counts of playable ranked tasks by category and difficulty.", {}, []),
    _fn(
        "search_similar_tasks",
        "Most similar existing tasks (embedding cosine similarity). Similarity >= 0.90 will be rejected.",
        {"text": _STR},
        ["text"],
    ),
    _fn(
        "run_reference",
        "Run a reference solution in the sandbox on inputs; returns each output or error.",
        {"code": _STR, "inputs": _STRS},
        ["code", "inputs"],
    ),
    _fn(
        "solve_independently",
        "An independent model answers one input from the instructions alone (the cross-check).",
        {"instructions": _STR, "input": _STR},
        ["instructions", "input"],
    ),
    _fn(
        "test_prompt",
        "Run a player prompt through the real executor on inputs, scored against your reference solution.",
        {"prompt": _STR, "reference_solution": _STR, "inputs": _STRS, "checker": _STR},
        ["prompt", "reference_solution", "inputs", "checker"],
    ),
    _fn(
        "submit_task",
        "Submit the finished task. Code then cross-checks, gates, and de-duplicates it; this ends the run.",
        {
            "title": _STR,
            "category": _STR,
            "difficulty": {"type": "integer"},
            "instructions": _STR,
            "checker": _STR,
            "reference_solution": _STR,
            "inputs": _STRS,
            "edge_case_notes": _STRS,
            "bronze": _STR,
            "silver": _STR,
            "gold": _STR,
        },
        ["title", "category", "difficulty", "instructions", "checker", "reference_solution", "inputs", "bronze",
         "silver", "gold"],
    ),
]  # fmt: skip


TOOL_NAMES = {t["function"]["name"] for t in TOOLS}


class Tools:
    def __init__(self, llm: LLMClient, factory: sessionmaker, run_id: int) -> None:
        self.llm, self.factory, self.run_id = llm, factory, run_id
        self.verdict: pipeline.Verdict | None = None
        self.last_problems: list[str] = []

    async def get_pool_stats(self) -> dict:
        with self.factory() as db:
            tasks = db.scalars(select(Task).where(Task.mode == "ranked", Task.status == "valid")).all()
        return {
            "by_category": dict(Counter(t.category for t in tasks)),
            "by_difficulty": dict(Counter(t.difficulty for t in tasks)),
            "titles": [t.title for t in tasks],
        }

    async def search_similar_tasks(self, text: str) -> dict:
        await pipeline.backfill_embeddings(self.llm, self.factory)
        vectors = await self.llm.embed([text])
        if not vectors:
            return {"error": "embedding failed"}
        with self.factory() as db:
            return {"similar": [{"title": t, "similarity": s} for t, s in pipeline.nearest_tasks(db, vectors[0])]}

    async def run_reference(self, code: str, inputs: list[str]) -> dict:
        try:
            return {"results": await sandbox_client.run_reference(code, inputs[:16])}
        except sandbox_client.SandboxError as e:
            return {"error": str(e)}

    async def solve_independently(self, instructions: str, input: str) -> dict:  # noqa: A002 - tool schema name
        user = f"{instructions}\n\nInput:\n{input}"
        res = await self.llm.chat(Role.SOLVER, pipeline.SOLVER_SYSTEM, user, solver_settings())
        return {"answer": res.text, "error": res.error}

    async def test_prompt(self, prompt: str, reference_solution: str, inputs: list[str], checker: str) -> dict:
        if len(prompt) > PROMPT_BUDGET:
            return {"error": f"prompt is {len(prompt)} chars; the budget is {PROMPT_BUDGET}"}
        if checker not in checkers.CHECKERS:
            return {"error": f"unknown checker {checker}"}
        keys = await self.run_reference(reference_solution, inputs[:6])
        if "error" in keys:
            return keys
        outs = [await self.llm.chat(Role.EXECUTOR, prompt, i, executor_settings()) for i in inputs[:6]]
        scores = [
            pipeline._score_against_key(checker, o.text, k["output"]) if "output" in k else None
            for o, k in zip(outs, keys["results"], strict=True)
        ]
        valid = [s for s in scores if s is not None]
        return {"scores": scores, "mean": round(sum(valid) / len(valid), 3) if valid else None}

    async def submit_task(self, **fields) -> dict:
        try:
            spec = GeneratedSpec(**fields)
        except ValidationError as e:
            # Not final: the agent may fix the spec and resubmit within its tool budget.
            problems = [f"{'.'.join(map(str, x['loc']))}: {x['msg']}" for x in e.errors()]
            self.last_problems = problems
            return {
                "error": "invalid spec",
                "problems": problems,
                "next": "Fix every problem above and call submit_task again with the complete spec. "
                "Do not reply in text.",
            }
        self.verdict = await pipeline.evaluate_and_save(self.llm, self.factory, spec, self.run_id)
        return {"accepted": self.verdict.accepted, "reason": self.verdict.reason, "final": True}

    async def dispatch(self, name: str, arguments: str) -> dict:
        # Only declared tools are callable: the model can't reach other methods by name.
        fn: Callable[..., Awaitable[dict]] | None = getattr(self, name) if name in TOOL_NAMES else None
        if fn is None:
            return {"error": f"unknown tool {name}"}
        try:
            args = json.loads(arguments or "{}")
        except json.JSONDecodeError:
            return {"error": "arguments must be a JSON object"}
        if not isinstance(args, dict):
            return {"error": "arguments must be a JSON object"}
        try:
            return await fn(**args)
        except TypeError as e:  # wrong or missing arguments
            return {"error": f"bad arguments: {e}"}


async def run_agent(llm: LLMClient, tools: Tools) -> tuple[str, str | None, int, list[str]]:
    """Returns (outcome, reason, tool calls used, tool names in order)."""
    messages: list[dict] = [
        {"role": "system", "content": SYSTEM},
        {"role": "user", "content": "Design one new ranked task now."},
    ]
    used, trace, nudges = 0, [], 0
    while used < settings.generation_max_tool_calls:
        res = await llm.complete(Role.GENERATOR, messages, generator_settings(), tools=TOOLS)
        if res.error:
            return "error", f"generator call failed: {res.error}", used, trace
        if not res.tool_calls:
            if nudges == 2:
                return "error", "agent stopped without submitting", used, trace
            nudges += 1
            left = settings.generation_max_tool_calls - used
            messages += [
                {"role": "assistant", "content": res.text or ""},
                {
                    "role": "user",
                    "content": f"Text replies don't count. You have {left} tool calls left; only submit_task "
                    "finishes the run. Call a tool now.",
                },
            ]
            continue
        messages.append(
            {
                "role": "assistant",
                "content": res.text or "",
                "tool_calls": [
                    {"id": c["id"], "type": "function", "function": {"name": c["name"], "arguments": c["arguments"]}}
                    for c in res.tool_calls
                ],
            }
        )
        for call in res.tool_calls:
            used += 1
            trace.append(call["name"])
            result = await tools.dispatch(call["name"], call["arguments"])
            messages.append({"role": "tool", "tool_call_id": call["id"], "content": json.dumps(result)[:8000]})
            if tools.verdict is not None:
                return ("accepted" if tools.verdict.accepted else "rejected"), tools.verdict.reason, used, trace
            if used >= settings.generation_max_tool_calls:
                break
    return "error", "tool budget exhausted without a valid submission", used, trace


async def generate_one(llm: LLMClient, factory: sessionmaker) -> int:
    """One generation run, recorded in generation_runs whatever happens. Returns the run id."""
    with factory() as db:
        run = GenerationRun(model=settings.llm_generator_model, prompt_version=PROMPT_VERSION, details={})
        db.add(run)
        db.commit()
        run_id = run.id
    token = call_context.set({"generation_run_id": run_id})
    tools = Tools(llm, factory, run_id)
    try:
        outcome, reason, used, trace = await run_agent(llm, tools)
    except Exception as e:  # recorded, not raised: a broken run must not take the server down
        log.exception("generation run %s crashed", run_id)
        outcome, reason, used, trace = "error", f"crashed: {type(e).__name__}", 0, []
    finally:
        call_context.reset(token)
    with factory() as db:
        run = db.get(GenerationRun, run_id)
        run.outcome, run.reason, run.tool_calls, run.finished_at = outcome, reason, used, utcnow()
        run.task_id = tools.verdict.task_id if tools.verdict else None
        run.details = {
            "tools": trace,
            **({"last_spec_problems": tools.last_problems} if tools.last_problems and not tools.verdict else {}),
            **(tools.verdict.details if tools.verdict else {}),
        }
        db.commit()
    log.info("generation run %s: %s (%s) after %s tool calls", run_id, outcome, reason, used)
    return run_id
