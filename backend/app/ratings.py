"""Elo ratings (plans/09): applied once per ranked match, atomically, never twice.

Two guards make it idempotent: a conditional UPDATE that stamps `matches.rated_at` (only one caller can win
it), and UNIQUE(user_id, match_id) on rating_history. Users are locked in id order so two matches sharing a
player can't lose each other's update or deadlock.
"""

import logging
from dataclasses import dataclass

from sqlalchemy import select, update
from sqlalchemy.orm import Session

from app import realtime
from app.config import settings
from app.db import utcnow
from app.models import Match, MatchPlayer, RatingHistory, User

log = logging.getLogger(__name__)

RATED = ("complete", "forfeit")
SCORE = {"win": 1.0, "draw": 0.5, "loss": 0.0}


def expected(rating: float, opponent: float) -> float:
    return 1 / (1 + 10 ** ((opponent - rating) / 400))


def k_factor(games_played: int, vs_bot: bool) -> int:
    k = settings.elo_k_new if games_played < settings.elo_new_games else settings.elo_k
    # Bot games are less informative and farmable, so they count half (plans/08, D11).
    return k // 2 if vs_bot else k


@dataclass(frozen=True)
class Change:
    user_id: int
    old: int
    new: int
    k: int


def compute(players: list[tuple[User, str]]) -> list[Change]:
    """New ratings for a two-player match from (user, result) pairs. Bots keep their fixed rating."""
    (a, ra), (b, rb) = players
    changes = []
    for me, result, other in ((a, ra, b), (b, rb, a)):
        if me.is_bot:
            continue
        k = k_factor(me.games_played, vs_bot=other.is_bot)
        new = me.rating + k * (SCORE[result] - expected(me.rating, other.rating))
        changes.append(Change(me.id, me.rating, round(new), k))
    return changes


def apply(db: Session, match_id: int) -> bool:
    """Apply a finished ranked match's rating change. Returns False if it was already applied or doesn't count."""
    match = db.get(Match, match_id)
    if match is None or match.mode != "ranked" or match.status not in RATED:
        return False
    if not db.execute(
        update(Match).where(Match.id == match_id, Match.rated_at.is_(None)).values(rated_at=utcnow())
    ).rowcount:
        db.rollback()
        return False
    rows = list(db.scalars(select(MatchPlayer).where(MatchPlayer.match_id == match_id)))
    if len(rows) != 2 or any(r.result not in SCORE for r in rows):
        log.error("ranked match %s can't be rated: %s", match_id, [(r.user_id, r.result) for r in rows])
        db.commit()  # keep rated_at so it isn't retried forever
        return False
    users = {
        u.id: u
        for u in db.scalars(
            select(User).where(User.id.in_([r.user_id for r in rows])).order_by(User.id).with_for_update()
        )
    }
    changes = compute([(users[r.user_id], r.result) for r in rows])
    by_user = {r.user_id: r for r in rows}
    for c in changes:
        db.add(RatingHistory(user_id=c.user_id, match_id=match_id, old_rating=c.old, new_rating=c.new, k_factor=c.k))
        user = users[c.user_id]
        user.rating = c.new
        user.games_played += 1
        by_user[c.user_id].rating_before = c.old
        by_user[c.user_id].elo_delta = c.new - c.old
        realtime.emit(
            db,
            [c.user_id],
            {
                "type": "match_complete",
                "match_id": match_id,
                "result": by_user[c.user_id].result,
                "elo_delta": c.new - c.old,
                "new_rating": c.new,
            },
        )
    db.commit()
    log.info("rated match %s: %s", match_id, [(c.user_id, c.old, c.new) for c in changes])
    return True


def apply_pending(db: Session, limit: int = 50) -> list[int]:
    """Catch-up pass for the background loop: finished ranked matches not yet rated (e.g. a crash after judging)."""
    ids = db.scalars(
        select(Match.id)
        .where(Match.mode == "ranked", Match.status.in_(RATED), Match.rated_at.is_(None))
        .order_by(Match.id)
        .limit(limit)
    ).all()
    return [i for i in ids if apply(db, i)]
