from datetime import UTC, datetime, timedelta

from fastapi import APIRouter, BackgroundTasks, Depends, HTTPException, status
from sqlalchemy import func, select, update
from sqlalchemy.orm import Session, sessionmaker

from app.auth import current_user
from app.config import settings
from app.db import get_db, get_session_factory
from app.judging import judge_match
from app.llm import LLMClient, executor_settings, get_llm
from app.models import CaseResult, InjectionFlag, JudgeCall, Match, MatchPlayer, Task, User
from app.routers.tasks import prompt_limit, task_detail
from app.schemas import CaseResultOut, CreateMatch, JudgeCallOut, MatchCreated, MatchOut, Opponent, SubmitPrompt
from app.seed import HOUSE_BOT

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
    if body.judge_version is not None and not settings.is_admin(user.username):
        raise HTTPException(status.HTTP_403_FORBIDDEN, "only admins can choose the judge version")

    snapshot = executor_settings()
    creative = task.mode == "creative"
    match = Match(
        task_id=task.id,
        mode="creative" if creative else "practice",
        executor_model=snapshot["model"],
        executor_settings=snapshot,
        judge_version=(body.judge_version or settings.judge_version) if creative else None,
    )
    db.add(match)
    db.flush()
    db.add(MatchPlayer(match_id=match.id, user_id=user.id))
    if creative:
        # The house bot plays the task's baseline prompt; it has "submitted" from the start.
        bot = db.scalar(select(User).where(User.username == HOUSE_BOT))
        if bot is None:
            raise HTTPException(status.HTTP_503_SERVICE_UNAVAILABLE, "house bot not seeded")
        db.add(
            MatchPlayer(
                match_id=match.id,
                user_id=bot.id,
                prompt_text=task.baseline_prompt,
                prompt_chars=len(task.baseline_prompt or ""),
                submitted_at=datetime.now(UTC),
            )
        )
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

    # Every submit spends shared NRP capacity, so cap it per user (plans/13 T6). Counted in the DB, not memory.
    hour_ago = datetime.now(UTC) - timedelta(hours=1)
    recent = db.scalar(
        select(func.count())
        .select_from(MatchPlayer)
        .where(MatchPlayer.user_id == user.id, MatchPlayer.submitted_at >= hour_ago)
    )
    if recent >= settings.submits_per_hour:
        raise HTTPException(status.HTTP_429_TOO_MANY_REQUESTS, "submission limit reached; try again later")
    limit = prompt_limit(match.task)
    if len(body.prompt) > limit:
        raise HTTPException(status.HTTP_422_UNPROCESSABLE_ENTITY, f"prompt is over this task's {limit}-character limit")

    player.prompt_text = body.prompt
    player.prompt_chars = len(body.prompt)
    player.submitted_at = datetime.now(UTC)
    # Solo practice and house-bot matches move straight to judging once the human submits.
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
    opponent = next((p for p in match.players if p.user_id != user.id), None)
    done = match.status in ("complete", "judge_failed")

    results: list[CaseResultOut] = []
    if done:
        rows = sorted(
            db.query(CaseResult).filter_by(match_id=match_id, user_id=user.id).all(), key=lambda r: r.case.position
        )
        opponent_rows = (
            {r.case_id: r for r in db.query(CaseResult).filter_by(match_id=match_id, user_id=opponent.user_id)}
            if opponent
            else {}
        )
        flags = {f.case_id: f for f in db.query(InjectionFlag).filter_by(match_id=match_id, user_id=user.id)}
        calls: dict[int, list[JudgeCall]] = {}
        for c in db.query(JudgeCall).filter_by(match_id=match_id).order_by(JudgeCall.id):
            calls.setdefault(c.case_id, []).append(c)

        # Practice and creative modes reveal hidden cases after judging (plans/07); ranked will not.
        results = [
            CaseResultOut(
                case_number=i + 1,
                input=r.case.input,
                expected=r.case.expected,
                output=r.executor_output,
                score=r.score,
                error=r.error,
                latency_ms=r.latency_ms,
                opponent_output=opponent_rows[r.case_id].executor_output if r.case_id in opponent_rows else None,
                verdict=r.verdict,
                decided_by=r.decided_by,
                flag_reasons=flags[r.case_id].reasons if r.case_id in flags else None,
                judge_calls=[_judge_call_out(c, user.id) for c in calls.get(r.case_id, [])],
            )
            for i, r in enumerate(rows)
        ]

    return MatchOut(
        id=match.id,
        status=match.status,
        mode=match.mode,
        executor_model=match.executor_model,
        judge_version=match.judge_version,
        task=task_detail(match.task),
        prompt=player.prompt_text,
        prompt_chars=player.prompt_chars,
        final_score=player.final_score,
        result=player.result,
        opponent=Opponent(username=opponent.user.username, is_bot=opponent.user.is_bot) if opponent else None,
        results=results,
    )


def _judge_call_out(call: JudgeCall, user_id: int) -> JudgeCallOut:
    your_label = "A" if call.a_user_id == user_id else "B"
    if not call.parsed_ok or call.winner in (None, "tie"):
        verdict = "tie"
    else:
        verdict = "win" if call.winner == your_label else "loss"
    return JudgeCallOut(
        order=call.order, your_label=your_label, verdict=verdict, parsed_ok=call.parsed_ok, rationale=call.rationale
    )
