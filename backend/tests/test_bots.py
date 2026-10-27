"""Ranked bots and their prompts (plans/08, plans/17)."""

from fastapi.testclient import TestClient
from sqlalchemy import func, select
from sqlalchemy.orm import Session

from app.models import BotPrompt, Task, User
from app.seed import RANKED_BOTS, seed
from app.task_bank import TASKS


def test_three_ranked_bots_with_fixed_ratings(db: Session) -> None:
    bots = {u.username: u for u in db.scalars(select(User).where(User.bot_level.is_not(None)))}
    assert {name: (u.bot_level, u.rating, u.is_bot) for name, u in bots.items()} == {
        name: (level, rating, True) for name, (level, rating) in RANKED_BOTS.items()
    }


def test_every_task_has_its_three_measured_prompts(db: Session) -> None:
    by_level = {u.bot_level: u.id for u in db.scalars(select(User).where(User.bot_level.is_not(None)))}
    for spec in TASKS:
        task = db.scalar(select(Task).where(Task.slug == spec.slug))
        prompts = {
            p.bot_user_id: p.prompt_text for p in db.scalars(select(BotPrompt).where(BotPrompt.task_id == task.id))
        }
        assert prompts == {
            by_level["bronze"]: spec.bronze,
            by_level["silver"]: spec.silver,
            by_level["gold"]: spec.gold,
        }


def test_reseeding_syncs_prompts_without_duplicates(db: Session) -> None:
    row = db.scalar(select(BotPrompt).limit(1))
    row.prompt_text = "stale"
    db.commit()
    seed(db)
    seed(db)
    assert db.scalar(select(func.count()).select_from(BotPrompt)) == 3 * len(TASKS)
    db.refresh(row)
    assert row.prompt_text != "stale"


def test_bots_cannot_log_in(client: TestClient) -> None:
    for name in RANKED_BOTS:
        res = client.post("/api/auth/login", json={"username": name, "password": "password123"})
        assert res.status_code == 401


def test_bot_prompts_never_appear_in_task_responses(client: TestClient, auth: dict) -> None:
    body = " ".join(
        client.get(f"/api/tasks/{t['id']}", headers=auth).text for t in client.get("/api/tasks", headers=auth).json()
    )
    for spec in TASKS:
        assert spec.gold not in body and spec.silver not in body
