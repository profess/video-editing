"""Blind labeling for the evaluation (plans/14 E5/E6). Admin only, like the rest of /api/admin."""

import random
from typing import Literal

from fastapi import APIRouter, Depends, HTTPException, Query, status
from pydantic import BaseModel
from sqlalchemy import select
from sqlalchemy.exc import IntegrityError
from sqlalchemy.orm import Session

from app.auth import require_admin
from app.db import get_db
from app.models import CaseResult, EvalLabel, Match, MatchPlayer, TaskCase, User

router = APIRouter(prefix="/api/admin/labels", tags=["evaluation"])


class LabelIn(BaseModel):
    kind: Literal["ranked", "creative"]
    match_id: int
    case_id: int = 0
    a_user_id: int
    b_user_id: int
    winner: Literal["A", "B", "tie"]


def _labeled(db: Session, labeler: User, kind: str) -> set[tuple[int, int]]:
    rows = db.execute(
        select(EvalLabel.match_id, EvalLabel.case_id).where(EvalLabel.labeler_id == labeler.id, EvalLabel.kind == kind)
    ).all()
    return {(m, c) for m, c in rows}


@router.get("/next")
def next_item(
    kind: Literal["ranked", "creative"] = Query("ranked"),
    user: User = Depends(require_admin),
    db: Session = Depends(get_db),
) -> dict:
    """The next unlabeled pair, sides in random order, without the system's verdict or the players' names."""
    done = _labeled(db, user, kind)
    mode = "ranked" if kind == "ranked" else "creative"
    matches = db.scalars(select(Match).where(Match.mode == mode, Match.status == "complete").order_by(Match.id))
    for match in matches:
        players = [p for p in match.players if p.submitted_at is not None]
        if len(players) != 2:
            continue
        a, b = random.sample(players, 2)
        if kind == "ranked":
            if (match.id, 0) in done:
                continue
            return _item(kind, match, a, b, 0, a.prompt_text, b.prompt_text, None)
        outputs = {
            (r.user_id, r.case_id): r.executor_output
            for r in db.scalars(select(CaseResult).where(CaseResult.match_id == match.id))
        }
        for case in db.scalars(select(TaskCase).where(TaskCase.task_id == match.task_id, TaskCase.is_hidden)):
            if (match.id, case.id) not in done and (a.user_id, case.id) in outputs:
                return _item(
                    kind, match, a, b, case.id, outputs[(a.user_id, case.id)], outputs[(b.user_id, case.id)], case.input
                )
    return {"done": True}


def _item(kind, match: Match, a: MatchPlayer, b: MatchPlayer, case_id, text_a, text_b, case_input) -> dict:
    return {
        "done": False,
        "kind": kind,
        "match_id": match.id,
        "case_id": case_id,
        "a_user_id": a.user_id,
        "b_user_id": b.user_id,
        "task_title": match.task.title,
        "instructions": match.task.instructions,
        "case_input": case_input,
        "a": text_a,
        "b": text_b,
    }


@router.post("", status_code=status.HTTP_201_CREATED)
def save(body: LabelIn, user: User = Depends(require_admin), db: Session = Depends(get_db)) -> dict:
    players = {p.user_id for p in db.scalars(select(MatchPlayer).where(MatchPlayer.match_id == body.match_id))}
    if {body.a_user_id, body.b_user_id} != players or body.a_user_id == body.b_user_id:
        raise HTTPException(status.HTTP_422_UNPROCESSABLE_ENTITY, "sides must be the match's two players")
    db.add(EvalLabel(labeler_id=user.id, **body.model_dump()))
    try:
        db.commit()
    except IntegrityError:
        db.rollback()
        raise HTTPException(status.HTTP_409_CONFLICT, "already labeled") from None
    return {"ok": True}
