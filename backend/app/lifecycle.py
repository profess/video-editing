"""Match state machine, deadlines, and recovery (plans/07).

Every status change goes through `transition`, a conditional UPDATE: if another request or the sweeper got
there first, zero rows change and the caller does nothing. That is the guard against double judging and,
later, double rating updates (plans/09).
"""

import logging
from datetime import datetime, timedelta

from sqlalchemy import func, select, update
from sqlalchemy.orm import Session

from app import realtime
from app.config import settings
from app.db import utcnow
from app.models import Match, MatchPlayer, User

log = logging.getLogger(__name__)

ALLOWED = {
    "writing": {"judging", "forfeit", "void"},
    "judging": {"complete", "judge_failed"},
}
FINAL = {"complete", "judge_failed", "forfeit", "void"}


def grace() -> timedelta:
    return timedelta(seconds=settings.deadline_grace_s)


def transition(db: Session, match_id: int, frm: str, to: str) -> bool:
    """Move a match from `frm` to `to` if it is still in `frm`. Returns whether this call made the change."""
    if to not in ALLOWED.get(frm, set()):
        raise ValueError(f"illegal transition {frm} -> {to}")
    values: dict = {"status": to}
    if to == "judging":
        values["judging_started_at"] = utcnow()
    if to in FINAL:
        values["completed_at"] = utcnow()
    moved = db.execute(update(Match).where(Match.id == match_id, Match.status == frm).values(**values)).rowcount == 1
    if moved:
        log.info("match %s: %s -> %s", match_id, frm, to)
        # Delivered after commit; clients re-fetch the match over REST (plans/10).
        realtime.emit(db, human_ids(db, match_id), {"type": "status", "match_id": match_id, "status": to})
    return moved


def human_ids(db: Session, match_id: int) -> list[int]:
    return list(
        db.scalars(
            select(MatchPlayer.user_id)
            .join(User, User.id == MatchPlayer.user_id)
            .where(MatchPlayer.match_id == match_id, User.is_bot.is_(False))
        )
    )


def past_deadline(match: Match, now: datetime | None = None) -> bool:
    return match.deadline is not None and (now or utcnow()) > match.deadline + grace()


def start_judging_if_ready(db: Session, match_id: int) -> bool:
    """WRITING → JUDGING once every player has submitted. Call it in a fresh transaction after committing a
    submission, so two simultaneous submits can't each miss the other's (plans/07)."""
    waiting = db.scalar(
        select(func.count())
        .select_from(MatchPlayer)
        .where(MatchPlayer.match_id == match_id, MatchPlayer.submitted_at.is_(None))
    )
    return waiting == 0 and transition(db, match_id, "writing", "judging")


def close_expired(db: Session, match: Match) -> str | None:
    """At the deadline: auto-submit drafts, then judge, forfeit, or void. Returns the new status, if any."""
    players = list(match.players)
    for p in players:
        if p.submitted_at is None and p.prompt_text and p.prompt_text.strip():
            p.submitted_at = match.deadline
            p.prompt_chars = len(p.prompt_text)
            p.auto_submitted = True
    db.flush()
    submitted = [p for p in players if p.submitted_at is not None]
    if len(submitted) == len(players):
        to = "judging"
    elif not submitted:
        to = "void"
    else:
        to = "forfeit"
    if not transition(db, match.id, "writing", to):
        return None
    if to == "forfeit":
        for p in players:
            p.result = "win" if p.submitted_at is not None else "loss"
    return to


def sweep(db: Session, now: datetime | None = None) -> list[int]:
    """Close every WRITING match past its deadline plus grace. Returns ids that moved to JUDGING."""
    now = now or utcnow()
    expired = db.scalars(
        select(Match).where(Match.status == "writing", Match.deadline.is_not(None), Match.deadline < now - grace())
    ).all()
    to_judge = []
    for match in expired:
        if close_expired(db, match) == "judging":
            to_judge.append(match.id)
    db.commit()
    return to_judge


def stuck_judging(db: Session, now: datetime | None = None, skip: set[int] = frozenset()) -> list[int]:
    """Matches still JUDGING long after they started: their judge task died (for example a restart)."""
    cutoff = (now or utcnow()) - timedelta(seconds=settings.judging_recover_after_s)
    ids = db.scalars(select(Match.id).where(Match.status == "judging", Match.judging_started_at < cutoff)).all()
    return [i for i in ids if i not in skip]
