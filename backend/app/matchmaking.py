"""Ranked queue: human pairing within a widening rating window, bot fallback, task choice (plans/08).

Runs inside the lifecycle loop (one process, plans/04). Queue rows are locked with FOR UPDATE SKIP LOCKED, so
even two concurrent ticks can't put one player in two matches.
"""

import logging
import random
from dataclasses import dataclass
from datetime import datetime, timedelta

from sqlalchemy import delete, func, select
from sqlalchemy.orm import Session

from app import lifecycle, realtime
from app.config import settings
from app.db import utcnow
from app.llm import executor_settings
from app.models import BotPrompt, Match, MatchPlayer, QueueEntry, Task, User

log = logging.getLogger(__name__)

ACTIVE = ("writing", "judging")


def window(waited_s: float) -> int:
    """Rating window: ±100 at first, +50 every 5s waited, capped at ±400 (plans/08)."""
    return min(settings.queue_window_start + settings.queue_window_step * int(waited_s // 5), settings.queue_window_max)


def bot_in_s(waited_s: float) -> float:
    return max(0.0, settings.bot_wait_s - waited_s)


def active_ranked_match(db: Session, user_id: int) -> int | None:
    return db.scalar(
        select(Match.id)
        .join(MatchPlayer, MatchPlayer.match_id == Match.id)
        .where(MatchPlayer.user_id == user_id, Match.mode == "ranked", Match.status.in_(ACTIVE))
        .order_by(Match.id.desc())
        .limit(1)
    )


def last_opponent(db: Session, user_id: int) -> int | None:
    """The other player in this user's most recent ranked match (no back-to-back rematches, plans/08)."""
    last = db.scalar(
        select(Match.id)
        .join(MatchPlayer, MatchPlayer.match_id == Match.id)
        .where(MatchPlayer.user_id == user_id, Match.mode == "ranked")
        .order_by(Match.id.desc())
        .limit(1)
    )
    if last is None:
        return None
    return db.scalar(select(MatchPlayer.user_id).where(MatchPlayer.match_id == last, MatchPlayer.user_id != user_id))


def difficulty_band(rating: float) -> range:
    if rating < 1100:
        return range(1, 3)
    if rating <= 1400:
        return range(2, 4)
    return range(3, 6)


def choose_task(db: Session, user_ids: list[int], need_bot_prompts: bool, rng: random.Random) -> Task | None:
    """Prefer a task neither player has seen, in their difficulty band; else the least recently seen."""
    tasks = list(db.scalars(select(Task).where(Task.status == "valid", Task.mode == "ranked")))
    if need_bot_prompts:
        with_prompts = set(db.scalars(select(BotPrompt.task_id).distinct()))
        tasks = [t for t in tasks if t.id in with_prompts]
    if not tasks:
        return None
    last_seen = dict(
        db.execute(
            select(Match.task_id, func.max(Match.started_at))
            .join(MatchPlayer, MatchPlayer.match_id == Match.id)
            .where(MatchPlayer.user_id.in_(user_ids))
            .group_by(Match.task_id)
        ).all()
    )
    avg = sum(db.get(User, u).rating for u in user_ids) / len(user_ids)
    band = difficulty_band(avg)

    def key(t: Task) -> tuple:
        # Unseen first; among seen ones the longest ago; then in-band difficulty; then random.
        seen = last_seen.get(t.id)
        return (seen is not None, seen.timestamp() if seen else 0.0, t.difficulty not in band, rng.random())

    choice = min(tasks, key=key)
    if choice.id in last_seen:
        log.info("task pool exhausted for users %s; repeating %s", user_ids, choice.slug)
    return choice


@dataclass
class Pairing:
    entries: list[QueueEntry]
    bot: User | None = None


def find_pairings(db: Session, now: datetime) -> list[Pairing]:
    entries = list(db.scalars(select(QueueEntry).order_by(QueueEntry.joined_at).with_for_update(skip_locked=True)))
    taken: set[int] = set()
    pairings: list[Pairing] = []
    for e in entries:
        if e.id in taken:
            continue
        waited = (now - e.joined_at).total_seconds()
        avoid = last_opponent(db, e.user_id)
        candidates = [
            c
            for c in entries
            if c.id != e.id
            and c.id not in taken
            and c.user_id != avoid
            and abs(c.rating_at_join - e.rating_at_join) <= window(waited)
        ]
        if candidates:
            other = min(candidates, key=lambda c: (abs(c.rating_at_join - e.rating_at_join), c.joined_at))
            taken |= {e.id, other.id}
            pairings.append(Pairing([e, other]))
        elif waited >= settings.bot_wait_s:
            bots = list(db.scalars(select(User).where(User.bot_level.is_not(None))))
            if bots:
                taken.add(e.id)
                pairings.append(Pairing([e], min(bots, key=lambda b: abs(b.rating - e.rating_at_join))))
    return pairings


def create_ranked_match(db: Session, pairing: Pairing, now: datetime, rng: random.Random) -> int | None:
    user_ids = [e.user_id for e in pairing.entries]
    task = choose_task(db, user_ids, need_bot_prompts=pairing.bot is not None, rng=rng)
    if task is None:
        log.error("no ranked task available for %s", user_ids)
        return None
    snapshot = executor_settings()
    writing = timedelta(seconds=settings.writing_time_s)
    match = Match(
        task_id=task.id,
        mode="ranked",
        executor_model=snapshot["model"],
        executor_settings=snapshot,
        started_at=now,
        deadline=now + writing,
    )
    db.add(match)
    db.flush()
    for user_id in user_ids:
        db.add(MatchPlayer(match_id=match.id, user_id=user_id))
    if pairing.bot is not None:
        prompt = db.scalar(
            select(BotPrompt.prompt_text).where(BotPrompt.task_id == task.id, BotPrompt.bot_user_id == pairing.bot.id)
        )
        # The bot "types" its prompt and submits partway through the timer (plans/08, plans/16 §6). The full text
        # is stored now; the API never shows an opponent's prompt before the match ends (plans/13 T5).
        finish = now + writing * rng.uniform(settings.bot_finish_min, settings.bot_finish_max)
        db.add(MatchPlayer(match_id=match.id, user_id=pairing.bot.id, prompt_text=prompt, bot_finish_at=finish))
    db.execute(delete(QueueEntry).where(QueueEntry.id.in_([e.id for e in pairing.entries])))
    realtime.emit(db, user_ids, {"type": "match_found", "match_id": match.id})
    opponent = pairing.bot.username if pairing.bot else "human"
    log.info("ranked match %s: users %s vs %s on %s", match.id, user_ids, opponent, task.slug)
    return match.id


def tick(db: Session, now: datetime | None = None, rng: random.Random | None = None) -> list[int]:
    """One matchmaker pass: drop stale entries, pair, create matches. Returns new match ids."""
    now = now or utcnow()
    rng = rng or random.Random()
    db.execute(delete(QueueEntry).where(QueueEntry.last_seen_at < now - timedelta(seconds=settings.queue_stale_s)))
    created = []
    for pairing in find_pairings(db, now):
        match_id = create_ranked_match(db, pairing, now, rng)
        if match_id is not None:
            created.append(match_id)
    db.commit()
    return created


def bot_submits(db: Session, now: datetime | None = None) -> list[int]:
    """Bots whose finish time has come submit. Returns match ids that are now ready for judging."""
    now = now or utcnow()
    due = db.scalars(
        select(MatchPlayer)
        .join(Match, Match.id == MatchPlayer.match_id)
        .where(Match.status == "writing", MatchPlayer.bot_finish_at <= now, MatchPlayer.submitted_at.is_(None))
    ).all()
    for p in due:
        p.submitted_at = p.bot_finish_at
        p.prompt_chars = len(p.prompt_text or "")
        realtime.emit(db, lifecycle.human_ids(db, p.match_id), {"type": "opponent_submitted", "match_id": p.match_id})
    db.commit()
    ready = [p.match_id for p in due if lifecycle.start_judging_if_ready(db, p.match_id)]
    db.commit()
    return ready
