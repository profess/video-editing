import asyncio
from datetime import timedelta

from fastapi import APIRouter, Depends, HTTPException, Query, status
from sqlalchemy import case, func, select
from sqlalchemy.orm import Session, sessionmaker

from app.auth import require_admin
from app.db import get_db, get_session_factory, utcnow
from app.generation import agent
from app.llm import LLMClient, get_llm
from app.models import GenerationRun, InjectionFlag, LLMCall, Match, QueueEntry, TaskCase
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


@router.get("/stats")
def stats(db: Session = Depends(get_db)) -> dict:
    """Operational snapshot (plans/15): queue, live matches, and the last hour of LLM calls per role."""
    since = utcnow() - timedelta(hours=1)
    rows = db.execute(
        select(
            LLMCall.role,
            func.count(),
            func.sum(case((LLMCall.error.is_not(None), 1), else_=0)),
            func.avg(LLMCall.latency_ms),
            func.sum(LLMCall.input_tokens),
            func.sum(LLMCall.output_tokens),
        )
        .where(LLMCall.created_at >= since)
        .group_by(LLMCall.role)
    ).all()
    by_status = dict(db.execute(select(Match.status, func.count()).group_by(Match.status)).all())
    return {
        "queue_length": db.scalar(select(func.count()).select_from(QueueEntry)),
        "matches_writing": by_status.get("writing", 0),
        "matches_judging": by_status.get("judging", 0),
        "llm_last_hour": [
            {
                "role": role,
                "calls": n,
                "errors": int(errors or 0),
                "error_rate": round(int(errors or 0) / n, 3),  # MariaDB SUM() returns Decimal
                "avg_latency_ms": round(float(latency or 0)),
                "input_tokens": int(tin or 0),
                "output_tokens": int(tout or 0),
            }
            for role, n, errors, latency, tin, tout in rows
        ],
    }


# Background generation runs started from the admin page; references kept so they aren't garbage-collected.
_generation_tasks: set[asyncio.Task] = set()


@router.post("/generate", status_code=status.HTTP_202_ACCEPTED)
async def generate(
    count: int = Query(1, ge=1, le=5),
    factory: sessionmaker = Depends(get_session_factory),
    llm: LLMClient = Depends(get_llm),
) -> dict:
    """Start `count` generation runs, one after another, in the background (plans/06)."""

    async def run_all() -> None:
        for _ in range(count):
            await agent.generate_one(llm, factory)

    task = asyncio.create_task(run_all())
    _generation_tasks.add(task)
    task.add_done_callback(_generation_tasks.discard)
    return {"started": count}


@router.get("/generation-runs")
def generation_runs(db: Session = Depends(get_db)) -> list[dict]:
    runs = db.scalars(select(GenerationRun).order_by(GenerationRun.id.desc()).limit(50))
    return [
        {
            "id": r.id,
            "outcome": r.outcome,
            "reason": r.reason,
            "task_id": r.task_id,
            "tool_calls": r.tool_calls,
            "started_at": r.started_at,
            "finished_at": r.finished_at,
            "details": r.details,
        }
        for r in runs
    ]
