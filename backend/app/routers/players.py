"""Leaderboard, profiles, and match history (plans/09, plans/11)."""

from fastapi import APIRouter, Depends, HTTPException, Query, status
from sqlalchemy import func, select
from sqlalchemy.orm import Session

from app.auth import current_user
from app.config import settings
from app.db import get_db
from app.models import Match, MatchPlayer, RatingHistory, Task, User
from app.schemas import BotLine, LeaderboardOut, LeaderboardRow, MatchSummary, Profile, RatingPoint

router = APIRouter(prefix="/api", tags=["players"], dependencies=[Depends(current_user)])

FINISHED = ("complete", "forfeit")


def _records(db: Session, user_ids: list[int]) -> dict[int, dict[str, int]]:
    """Ranked W/D/L per user."""
    rows = db.execute(
        select(MatchPlayer.user_id, MatchPlayer.result, func.count())
        .join(Match, Match.id == MatchPlayer.match_id)
        .where(MatchPlayer.user_id.in_(user_ids), Match.mode == "ranked", Match.status.in_(FINISHED))
        .group_by(MatchPlayer.user_id, MatchPlayer.result)
    ).all()
    out = {u: {"win": 0, "draw": 0, "loss": 0} for u in user_ids}
    for user_id, result, n in rows:
        if result in out[user_id]:
            out[user_id][result] = n
    return out


def _ranked_humans():
    return select(User).where(User.is_bot.is_(False), User.games_played >= settings.leaderboard_min_games)


@router.get("/leaderboard", response_model=LeaderboardOut)
def leaderboard(
    cursor: int = Query(0, ge=0), limit: int = Query(50, ge=1, le=100), db: Session = Depends(get_db)
) -> LeaderboardOut:
    users = list(db.scalars(_ranked_humans().order_by(User.rating.desc(), User.id).offset(cursor).limit(limit + 1)))
    page, more = users[:limit], len(users) > limit
    records = _records(db, [u.id for u in page])
    rows = [
        LeaderboardRow(
            rank=cursor + i + 1,
            username=u.username,
            rating=u.rating,
            games_played=u.games_played,
            wins=records[u.id]["win"],
            draws=records[u.id]["draw"],
            losses=records[u.id]["loss"],
        )
        for i, u in enumerate(page)
    ]
    # Bots never appear in the ranking; they are reference lines ("you're above bot_silver").
    bots = [
        BotLine(username=b.username, rating=b.rating, level=b.bot_level)
        for b in db.scalars(select(User).where(User.bot_level.is_not(None)).order_by(User.rating))
    ]
    return LeaderboardOut(
        players=rows, bots=bots, next_cursor=cursor + limit if more else None, min_games=settings.leaderboard_min_games
    )


def _summaries(db: Session, user: User, cursor: int, limit: int) -> list[MatchSummary]:
    mine = list(
        db.scalars(
            select(MatchPlayer)
            .join(Match, Match.id == MatchPlayer.match_id)
            .where(MatchPlayer.user_id == user.id)
            .order_by(Match.id.desc())
            .offset(cursor)
            .limit(limit)
        )
    )
    out = []
    for p in mine:
        m = p.match
        opponent = next((o for o in m.players if o.user_id != user.id), None)
        out.append(
            MatchSummary(
                id=m.id,
                mode=m.mode,
                status=m.status,
                task_title=db.get(Task, m.task_id).title,
                started_at=m.started_at,
                result=p.result,
                final_score=p.final_score,
                elo_delta=p.elo_delta,
                opponent=opponent.user.username if opponent else None,
                opponent_is_bot=opponent.user.is_bot if opponent else None,
            )
        )
    return out


@router.get("/me/matches", response_model=list[MatchSummary])
def my_matches(
    cursor: int = Query(0, ge=0),
    limit: int = Query(20, ge=1, le=100),
    user: User = Depends(current_user),
    db: Session = Depends(get_db),
) -> list[MatchSummary]:
    return _summaries(db, user, cursor, limit)


@router.get("/users/{username}", response_model=Profile)
def profile(username: str, db: Session = Depends(get_db)) -> Profile:
    user = db.scalar(select(User).where(func.lower(User.username) == username.lower()))
    if user is None:
        raise HTTPException(status.HTTP_404_NOT_FOUND, "player not found")
    record = _records(db, [user.id])[user.id]
    history = db.scalars(select(RatingHistory).where(RatingHistory.user_id == user.id).order_by(RatingHistory.id))
    rank = None
    if not user.is_bot and user.games_played >= settings.leaderboard_min_games:
        above = select(func.count()).select_from(_ranked_humans().where(User.rating > user.rating).subquery())
        rank = db.scalar(above) + 1
    return Profile(
        username=user.username,
        rating=user.rating,
        games_played=user.games_played,
        is_bot=user.is_bot,
        rank=rank,
        wins=record["win"],
        draws=record["draw"],
        losses=record["loss"],
        history=[RatingPoint(match_id=h.match_id, rating=h.new_rating, at=h.created_at) for h in history],
        # Other players' match lists are not public; profiles show ratings and records only.
        recent=[],
    )
