from fastapi import APIRouter, Depends, HTTPException, status
from sqlalchemy import select
from sqlalchemy.orm import Session

from app.auth import require_admin
from app.db import get_db
from app.models import InjectionFlag, Match, TaskCase
from app.schemas import InjectionFlagOut

router = APIRouter(prefix="/api/admin", tags=["admin"], dependencies=[Depends(require_admin)])


@router.get("/injection-flags", response_model=list[InjectionFlagOut])
def list_flags(db: Session = Depends(get_db)) -> list[InjectionFlagOut]:
    rows = db.execute(
        select(InjectionFlag, Match, TaskCase)
        .join(Match, Match.id == InjectionFlag.match_id)
        .join(TaskCase, TaskCase.id == InjectionFlag.case_id)
        .order_by(InjectionFlag.id.desc())
        .limit(200)
    ).all()
    return [
        InjectionFlagOut(
            id=flag.id,
            match_id=flag.match_id,
            username=flag.user.username,
            task_title=match.task.title,
            case_input=case.input,
            detector=flag.detector,
            reasons=flag.reasons,
            output_excerpt=flag.output_excerpt,
            reviewed=flag.reviewed,
            created_at=flag.created_at,
        )
        for flag, match, case in rows
    ]


@router.post("/injection-flags/{flag_id}/review", status_code=status.HTTP_204_NO_CONTENT)
def mark_reviewed(flag_id: int, db: Session = Depends(get_db)) -> None:
    flag = db.get(InjectionFlag, flag_id)
    if flag is None:
        raise HTTPException(status.HTTP_404_NOT_FOUND, "flag not found")
    flag.reviewed = True
    db.commit()
