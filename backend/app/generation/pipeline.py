"""Everything after submit_task (plans/06): cross-check, gate, de-duplication, save. Code decides; the agent can't
approve its own task.

  1. Run the agent's reference solution on every input in the sandbox      → answer key B
  2. An independent solver (sees only instructions + one input) answers   → answer A
  3. Keep cases where checker(A, B) == 1; need ≥ 10 kept                  (D4)
  4. The plans/17 gate on the kept cases with the agent's three prompts   (bronze/silver/gold, 400-char budget)
  5. Embedding similarity to every existing task < 0.90                    (MariaDB VEC_DISTANCE_COSINE)
  6. Save the task as valid or rejected, with bot prompts if valid
"""

import asyncio
import json
import logging
import math
import re
from dataclasses import dataclass, field

from sqlalchemy import select, text
from sqlalchemy.orm import Session, sessionmaker

from app import checkers
from app.config import settings
from app.generation import sandbox_client
from app.generation.spec import PROMPT_BUDGET, GeneratedSpec
from app.llm import LLMClient, Role, executor_settings, solver_settings
from app.models import BotPrompt, Task, TaskCase, User
from app.task_bank import gate
from app.task_bank.spec import Case, TaskSpec

log = logging.getLogger(__name__)

MIN_KEPT = 10  # 1 sample + ≥ 6 hidden + 3 validation
VALIDATION = 3
MAX_HIDDEN = 10
GATE_RUNS = 2  # enough to catch an unstable task; the handwritten bank used 3

SOLVER_SYSTEM = (
    "You are given a task's instructions and one input. Follow the instructions exactly and output only what "
    "they ask for, in exactly the format they specify. Do not explain."
)


@dataclass
class Verdict:
    accepted: bool
    reason: str | None
    details: dict = field(default_factory=dict)
    task_id: int | None = None


def _expected_ok(checker: str, output: str) -> bool:
    if checker in ("json_fields", "json_equal"):
        try:
            value = json.loads(output)
        except json.JSONDecodeError:
            return False
        return isinstance(value, dict) if checker == "json_fields" else True
    return bool(output.strip())


def _score_against_key(checker: str, answer: str | None, expected: str) -> float:
    if answer is None:
        return 0.0
    if checker == "final_answer":
        return checkers.score(checker, answer, expected)
    return checkers.score(checker, answer.strip(), expected)


async def cross_check(llm: LLMClient, spec: GeneratedSpec) -> tuple[list[Case], dict]:
    """Steps 1–3. Returns the kept cases (input, reference answer) and counts for the report."""
    results = await sandbox_client.run_reference(spec.reference_solution, spec.inputs)
    answers = await asyncio.gather(
        *(
            llm.chat(Role.SOLVER, SOLVER_SYSTEM, f"{spec.instructions}\n\nInput:\n{i}", solver_settings())
            for i in spec.inputs
        )
    )
    kept, crashed, bad_key, disagreed = [], 0, 0, 0
    for case_input, ref, ans in zip(spec.inputs, results, answers, strict=True):
        if "output" not in ref:
            crashed += 1
        elif not _expected_ok(spec.checker, ref["output"]):
            bad_key += 1
        elif _score_against_key(spec.checker, ans.text, ref["output"]) == 1.0:
            kept.append(Case(case_input, ref["output"]))
        else:
            disagreed += 1
    return kept, {
        "inputs": len(spec.inputs),
        "kept": len(kept),
        "reference_crashed": crashed,
        "reference_bad_format": bad_key,
        "solver_disagreed": disagreed,
    }


def _cosine(a: list[float], b: list[float]) -> float:
    dot = sum(x * y for x, y in zip(a, b, strict=False))
    na, nb = math.sqrt(sum(x * x for x in a)), math.sqrt(sum(y * y for y in b))
    return dot / (na * nb) if na and nb else 0.0


def nearest_tasks(db: Session, vector: list[float], k: int = 3) -> list[tuple[str, float]]:
    """(title, cosine similarity) of the k most similar tasks that have embeddings."""
    if db.get_bind().dialect.name == "mysql":
        rows = db.execute(
            text(
                "SELECT title, VEC_DISTANCE_COSINE(embedding, VEC_FromText(:v)) AS d FROM tasks "
                "WHERE embedding IS NOT NULL ORDER BY d LIMIT :k"
            ),
            {"v": json.dumps(vector), "k": k},
        ).all()
        return [(title, round(1 - float(d), 4)) for title, d in rows]
    tasks = db.scalars(select(Task).where(Task.embedding.is_not(None))).all()
    scored = sorted(((t.title, round(_cosine(vector, t.embedding), 4)) for t in tasks), key=lambda x: -x[1])
    return scored[:k]


def _embed_text(title: str, instructions: str) -> str:
    return f"{title}\n{instructions}"


async def backfill_embeddings(llm: LLMClient, factory: sessionmaker) -> int:
    """Existing tasks (e.g. the handwritten bank) need embeddings before duplicates can be checked against them."""
    with factory() as db:
        rows = db.scalars(select(Task).where(Task.embedding.is_(None)))
        missing = [(t.id, _embed_text(t.title, t.instructions)) for t in rows]
    if not missing:
        return 0
    vectors = await llm.embed([t for _, t in missing])
    if vectors is None:
        return 0
    with factory() as db:
        for (task_id, _), vec in zip(missing, vectors, strict=True):
            db.get(Task, task_id).embedding = vec
        db.commit()
    return len(missing)


def _slug(title: str, run_id: int) -> str:
    base = re.sub(r"[^a-z0-9]+", "-", title.lower()).strip("-")[:40] or "task"
    return f"gen{run_id}-{base}"


async def evaluate_and_save(llm: LLMClient, factory: sessionmaker, spec: GeneratedSpec, run_id: int) -> Verdict:
    try:
        kept, counts = await cross_check(llm, spec)
    except sandbox_client.SandboxError as e:
        return Verdict(False, f"reference_rejected: {e}", {"stage": "sandbox"})
    details: dict = {"cross_check": counts}
    if len(kept) < MIN_KEPT:
        return Verdict(False, f"too_many_disagreements: kept {len(kept)} of {len(spec.inputs)}", details)

    sample, hidden, validation = kept[0], kept[1 : len(kept) - VALIDATION][:MAX_HIDDEN], kept[-VALIDATION:]
    candidate = TaskSpec(
        slug=_slug(spec.title, run_id),
        title=spec.title,
        category=spec.category,
        difficulty=spec.difficulty,
        checker=spec.checker,
        instructions=spec.instructions,
        sample=sample,
        hidden=hidden,
        validation=validation,
        bronze=spec.bronze,
        silver=spec.silver,
        gold=spec.gold,
        max_prompt_chars=PROMPT_BUDGET,
    )
    exec_settings = executor_settings()
    prompts = candidate.prompts().values()
    tier_results = await asyncio.gather(
        *(gate.score_prompt(llm, p, hidden, spec.checker, exec_settings, GATE_RUNS) for p in prompts)
    )
    tiers = dict(zip(("bronze", "silver", "gold"), tier_results, strict=True))
    validation_gold = await gate.score_prompt(llm, spec.gold, validation, spec.checker, exec_settings, 1)
    results = gate.checks(candidate, tiers, gate.best_constant(candidate), validation_gold.mean)

    await backfill_embeddings(llm, factory)
    [vector] = await llm.embed([_embed_text(spec.title, spec.instructions)]) or [None]
    with factory() as db:
        nearest = nearest_tasks(db, vector) if vector else []
    top = nearest[0][1] if nearest else 0.0
    threshold = settings.generation_duplicate_similarity
    closest = nearest[0][0] if nearest else "—"
    results["not_duplicate"] = (top < threshold, f"most similar: {closest} ({top:.2f} < {threshold})")

    details |= {
        "tiers": {k: round(v.mean, 3) for k, v in tiers.items()},
        "validation_gold": round(validation_gold.mean, 3),
        "checks": {k: {"ok": ok, "detail": d} for k, (ok, d) in results.items()},
        "nearest": nearest,
    }
    accepted = all(ok for ok, _ in results.values())
    reason = None if accepted else ", ".join(k for k, (ok, _) in results.items() if not ok)
    task_id = _save(factory, candidate, spec, run_id, accepted, reason, vector)
    return Verdict(accepted, reason, details, task_id)


def _save(
    factory: sessionmaker,
    spec: TaskSpec,
    generated: GeneratedSpec,
    run_id: int,
    accepted: bool,
    reason: str | None,
    vector: list[float] | None,
) -> int:
    with factory() as db:
        task = Task(
            slug=spec.slug,
            title=spec.title,
            category=spec.category,
            instructions=spec.instructions,
            difficulty=spec.difficulty,
            status="valid" if accepted else "rejected",
            mode="ranked",
            max_prompt_chars=spec.max_prompt_chars,
            source="generated",
            generation_run_id=run_id,
            reject_reason=reason,
            reference_solution=generated.reference_solution,
            embedding=vector,
        )
        db.add(task)
        db.flush()
        for position, (case, hidden) in enumerate([(spec.sample, False)] + [(c, True) for c in spec.hidden]):
            db.add(
                TaskCase(
                    task_id=task.id,
                    position=position,
                    input=case.input,
                    expected=case.expected,
                    checker=spec.checker,
                    is_hidden=hidden,
                )
            )
        if accepted:
            bots = {u.bot_level: u.id for u in db.scalars(select(User).where(User.bot_level.is_not(None)))}
            for level, prompt in spec.prompts().items():
                if level in bots:
                    db.add(BotPrompt(task_id=task.id, bot_user_id=bots[level], prompt_text=prompt, source="generated"))
        db.commit()
        return task.id
