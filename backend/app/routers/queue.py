"""Ranked queue endpoints (plans/08). Matching itself happens in the background loop (app/jobs.py)."""

from fastapi import APIRouter, Depends, HTTPException, status
from sqlalchemy import select
from sqlalchemy.exc import IntegrityError
from sqlalchemy.orm import Session

from app import matchmaking
from app.auth import current_user
from app.db import get_db, utcnow
from app.models import QueueEntry, User
from app.schemas import QueueStatus

router = APIRouter(prefix="/api/queue", tags=["queue"])


def _entry(db: Session, user: User) -> QueueEntry | None:
    return db.scalar(select(QueueEntry).where(QueueEntry.user_id == user.id))


def _status(db: Session, user: User, entry: QueueEntry | None) -> QueueStatus:
    match_id = matchmaking.active_ranked_match(db, user.id)
    if entry is None:
        return QueueStatus(queued=False, match_id=match_id)
    waited = (utcnow() - entry.joined_at).total_seconds()
    return QueueStatus(
        queued=True,
        waited_s=round(waited, 1),
        window=matchmaking.window(waited),
        bot_in_s=round(matchmaking.bot_in_s(waited), 1),
        match_id=match_id,
    )


@router.post("", response_model=QueueStatus, status_code=status.HTTP_201_CREATED)
def join(user: User = Depends(current_user), db: Session = Depends(get_db)) -> QueueStatus:
    if matchmaking.active_ranked_match(db, user.id) is not None:
        raise HTTPException(status.HTTP_409_CONFLICT, "finish your current ranked match first")
    entry = QueueEntry(user_id=user.id, rating_at_join=user.rating)
    db.add(entry)
    try:
        db.commit()
    except IntegrityError:  # UNIQUE(user_id): already queued, even under a double click
        db.rollback()
        raise HTTPException(status.HTTP_409_CONFLICT, "already in the queue") from None
    return _status(db, user, entry)


@router.get("", response_model=QueueStatus)
def poll(user: User = Depends(current_user), db: Session = Depends(get_db)) -> QueueStatus:
    entry = _entry(db, user)
    if entry is not None:
        entry.last_seen_at = utcnow()  # heartbeat: entries nobody polls are dropped as closed tabs
        db.commit()
    return _status(db, user, entry)


@router.delete("", status_code=status.HTTP_204_NO_CONTENT)
def leave(user: User = Depends(current_user), db: Session = Depends(get_db)) -> None:
    entry = _entry(db, user)
    if entry is not None:
        db.delete(entry)
        db.commit()
