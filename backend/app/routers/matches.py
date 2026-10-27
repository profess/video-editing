from datetime import UTC, datetime

from fastapi import APIRouter, BackgroundTasks, Depends, HTTPException, status
from sqlalchemy import update
from sqlalchemy.orm import Session, sessionmaker

from app.auth import current_user
from app.db import get_db, get_session_factory
from app.judging import judge_match
from app.llm import LLMClient, executor_settings, get_llm
from app.models import CaseResult, Match, MatchPlayer, Task, User
from app.routers.tasks import task_detail
from app.schemas import CaseResultOut, CreateMatch, MatchCreated, MatchOut, SubmitPrompt

router = APIRouter(prefix="/api/matches", tags=["matches"])


def _player_match(db: Session, match_id: int, user: User) -> tuple[Match, MatchPlayer]:
    player = db.get(MatchPlayer, (match_id, user.id))
    # 404 rather than 403 so match ids can't be probed (plans/03).
    if player is None:
        raise HTTPException(status.HTTP_404_NOT_FOUND, "match not found")
    return player.match, player


@router.post("", response_model=MatchCreated, status_code=status.HTTP_201_CREATED)
def create_match(body: CreateMatch, user: User = Depends(current_user), db: Session = Depends(get_db)) -> MatchCreated:
    task = db.get(Task, body.task_id)
    if task is None or task.status != "valid":
        raise HTTPException(status.HTTP_404_NOT_FOUND, "task not found")
    snapshot = executor_settings()
    match = Match(task_id=task.id, mode="practice", executor_model=snapshot["model"], executor_settings=snapshot)
    db.add(match)
    db.flush()
    db.add(MatchPlayer(match_id=match.id, user_id=user.id))
    db.commit()
    return MatchCreated(id=match.id, status=match.status)


@router.post("/{match_id}/submit", response_model=MatchCreated, status_code=status.HTTP_202_ACCEPTED)
def submit(
    match_id: int,
    body: SubmitPrompt,
    background: BackgroundTasks,
    user: User = Depends(current_user),
    db: Session = Depends(get_db),
    session_factory: sessionmaker = Depends(get_session_factory),
    llm: LLMClient = Depends(get_llm),
) -> MatchCreated:
    match, player = _player_match(db, match_id, user)
    if player.submitted_at is not None or match.status != "writing":
        raise HTTPException(status.HTTP_409_CONFLICT, "already submitted")
    player.prompt_text = body.prompt
    player.prompt_chars = len(body.prompt)
    player.submitted_at = datetime.now(UTC)
    # Practice matches have one player, so submitting moves straight to judging.
    moved = db.execute(
        update(Match).where(Match.id == match_id, Match.status == "writing").values(status="judging")
    ).rowcount
    if not moved:
        db.rollback()
        raise HTTPException(status.HTTP_409_CONFLICT, "already submitted")
    db.commit()
    background.add_task(judge_match, match_id, session_factory, llm)
    return MatchCreated(id=match_id, status="judging")


@router.get("/{match_id}", response_model=MatchOut)
def get_match(match_id: int, user: User = Depends(current_user), db: Session = Depends(get_db)) -> MatchOut:
    match, player = _player_match(db, match_id, user)
    results: list[CaseResultOut] = []
    if match.status in ("complete", "judge_failed"):
        rows = db.query(CaseResult).filter_by(match_id=match_id, user_id=user.id).all()
        rows.sort(key=lambda r: r.case.position)
        # Practice mode reveals hidden cases after judging (plans/07); ranked will not.
        results = [
            CaseResultOut(
                case_number=i + 1,
                input=r.case.input,
                expected=r.case.expected,
                output=r.executor_output,
                score=r.score,
                error=r.error,
                latency_ms=r.latency_ms,
            )
            for i, r in enumerate(rows)
        ]
    return MatchOut(
        id=match.id,
        status=match.status,
        mode=match.mode,
        executor_model=match.executor_model,
        task=task_detail(match.task),
        prompt=player.prompt_text,
        prompt_chars=player.prompt_chars,
        final_score=player.final_score,
        results=results,
    )
