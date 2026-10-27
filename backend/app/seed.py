"""Idempotent seed of handwritten tasks (plans/17 ranked, plans/12 creative) and bots. Run: python -m app.seed"""

from sqlalchemy import select
from sqlalchemy.orm import Session

from app.db import SessionLocal
from app.models import BotPrompt, CaseResult, Task, TaskCase, User
from app.task_bank import TASKS

# Creative tasks (plans/12): no expected output; the judge compares against the house bot. Its prompt is
# deliberately lazy (plans/08 bronze bot) but states the hard limit — otherwise the bot loses every case
# on word count and any prompt that mentions the limit "wins" without being better.
CREATIVE_TASKS = [
    {
        "slug": "cold-email-cto",
        "title": "Cold email → busy CTO",
        "difficulty": 3,
        "instructions": (
            "Each test case describes a product and the person it's being pitched to. Your prompt must get the "
            "model to write a cold email that makes a busy CTO actually want to reply.\n\n"
            "Hard limit: 120 words — longer emails automatically lose the case. Each email is judged head-to-head "
            "against the house bot's email using the rubric."
        ),
        "rubric": [
            {"criterion": "Specific to this recipient and their company's situation", "weight": 3},
            {"criterion": "Clear, low-friction call to action", "weight": 2},
            {"criterion": "Concise and skimmable; no filler or hype", "weight": 2},
            {"criterion": "Professional, credible tone", "weight": 1},
        ],
        "constraints": {"max_words": 120},
        "baseline_prompt": "Write a cold email for the product described. Keep it under 120 words.",
        "cases": [
            (
                "Product: Ledgerly, automated SOC 2 evidence collection.\n"
                "Recipient: Priya Raman, CTO at a 40-person fintech startup that just announced its Series A.",
                False,
            ),
            (
                "Product: QueryPilot, finds slow Postgres queries and suggests indexes.\n"
                "Recipient: Tom Becker, CTO of a logistics company whose engineering blog recently described "
                "outages caused by database load.",
                True,
            ),
            (
                "Product: ShipSafe, feature flags and progressive rollouts.\n"
                "Recipient: Dana Okafor, CTO of a healthcare scheduling app that had a public bad-deploy incident "
                "last month.",
                True,
            ),
            (
                "Product: Onboardly, interactive codebase tours for new engineers.\n"
                "Recipient: Luis Moreno, CTO of a 200-engineer e-commerce company that plans to hire 50 engineers "
                "this year.",
                True,
            ),
        ],
    },
    {
        "slug": "explain-to-a-10-year-old",
        "title": "Explain it to a 10-year-old",
        "difficulty": 2,
        "instructions": (
            "Each test case names a concept. Your prompt must get the model to explain it so a curious "
            "10-year-old understands it and stays interested.\n\n"
            "Hard limit: 100 words — longer explanations automatically lose the case. Each explanation is judged "
            "head-to-head against the house bot's explanation using the rubric."
        ),
        "rubric": [
            {"criterion": "Accurate: nothing wrong or misleading", "weight": 3},
            {"criterion": "Understandable by a 10-year-old: simple words, concrete examples", "weight": 3},
            {"criterion": "Engaging: an analogy, story, or question that sparks curiosity", "weight": 2},
        ],
        "constraints": {"max_words": 100},
        "baseline_prompt": "Explain the concept to a 10-year-old in under 100 words.",
        "cases": [
            ("Concept: why the sky is blue", False),
            ("Concept: how vaccines work", True),
            ("Concept: what inflation is", True),
            ("Concept: why we have leap years", True),
        ],
    },
]

HOUSE_BOT = "house_bot"
# Ranked bots (plans/08): fixed ratings until calibrated against real players (plans/14). Their prompts are the
# bronze/silver/gold prompts measured by the task gate (plans/17).
RANKED_BOTS = {"bot_bronze": ("bronze", 1000), "bot_silver": ("silver", 1200), "bot_gold": ("gold", 1400)}


# The M2 task separated prompts by formatting only (plans/17); kept for old matches, no longer playable.
RETIRED_TASKS = ["invoice-json"]


def _seed_ranked(db: Session) -> None:
    """Handwritten ranked bank (plans/17). This file is the source of truth: existing rows are kept in sync."""
    for slug in RETIRED_TASKS:
        old = db.scalar(select(Task).where(Task.slug == slug))
        if old:
            old.status = "retired"
    for spec in TASKS:
        task = db.scalar(select(Task).where(Task.slug == spec.slug))
        if task is None:
            task = Task(slug=spec.slug, mode="ranked")
            db.add(task)
        task.title = spec.title
        task.category = spec.category
        task.instructions = spec.instructions
        task.difficulty = spec.difficulty
        task.status = spec.status
        task.max_prompt_chars = spec.max_prompt_chars
        db.flush()
        _sync_cases(db, task, [(spec.sample, False)] + [(c, True) for c in spec.hidden], spec.checker)


def _sync_cases(db: Session, task: Task, cases: list, checker: str) -> None:
    existing = {c.position: c for c in db.scalars(select(TaskCase).where(TaskCase.task_id == task.id))}
    for position, (case, hidden) in enumerate(cases):
        row = existing.pop(position, None) or TaskCase(task_id=task.id, position=position)
        row.input, row.expected, row.checker, row.is_hidden = case.input, case.expected, checker, hidden
        db.add(row)
    for row in existing.values():
        # A case removed from the bank. If past matches were scored on it, deleting it would break their
        # results and keeping it would keep judging it, so the task must be retired under a new slug instead.
        if db.scalar(select(CaseResult.id).where(CaseResult.case_id == row.id).limit(1)) is not None:
            raise RuntimeError(f"{task.slug}: case {row.position} was removed but has results; use a new slug")
        db.delete(row)


def _seed_creative(db: Session) -> None:
    for spec in CREATIVE_TASKS:
        existing = db.scalar(select(Task).where(Task.slug == spec["slug"]))
        if existing:
            # This file is the source of truth for handwritten tasks: keep deployed copies in sync.
            existing.instructions = spec["instructions"]
            existing.rubric = spec["rubric"]
            existing.constraints = spec["constraints"]
            existing.baseline_prompt = spec["baseline_prompt"]
            continue
        task = Task(
            slug=spec["slug"],
            title=spec["title"],
            category="creative",
            instructions=spec["instructions"],
            difficulty=spec["difficulty"],
            status="valid",
            mode="creative",
            rubric=spec["rubric"],
            constraints=spec["constraints"],
            baseline_prompt=spec["baseline_prompt"],
        )
        db.add(task)
        db.flush()
        for position, (case_input, hidden) in enumerate(spec["cases"]):
            db.add(
                TaskCase(
                    task_id=task.id,
                    position=position,
                    input=case_input,
                    expected="",
                    checker="judge",
                    is_hidden=hidden,
                )
            )


def _seed_bot(db: Session) -> None:
    if db.scalar(select(User).where(User.username == HOUSE_BOT)):
        return
    # "!" is not a valid hash, so the bot can never log in.
    db.add(User(username=HOUSE_BOT, password_hash="!", is_bot=True))


def _seed_ranked_bots(db: Session) -> None:
    bots = {}
    for username, (level, rating) in RANKED_BOTS.items():
        bot = db.scalar(select(User).where(User.username == username))
        if bot is None:
            bot = User(username=username, password_hash="!", is_bot=True, bot_level=level, rating=rating)
            db.add(bot)
            db.flush()
        bots[level] = bot
    for spec in TASKS:
        task = db.scalar(select(Task).where(Task.slug == spec.slug))
        for level, text in (("bronze", spec.bronze), ("silver", spec.silver), ("gold", spec.gold)):
            bot_id = bots[level].id
            row = db.scalar(select(BotPrompt).where(BotPrompt.task_id == task.id, BotPrompt.bot_user_id == bot_id))
            if row is None:
                db.add(BotPrompt(task_id=task.id, bot_user_id=bot_id, prompt_text=text, source="handwritten"))
            else:
                row.prompt_text = text  # the task bank is the source of truth


def seed(db: Session) -> None:
    _seed_ranked(db)
    _seed_creative(db)
    _seed_bot(db)
    db.flush()
    _seed_ranked_bots(db)
    db.commit()


if __name__ == "__main__":
    with SessionLocal() as session:
        seed(session)
    print("seed complete")
