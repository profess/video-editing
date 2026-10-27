from datetime import timedelta

from fastapi import APIRouter, BackgroundTasks, Depends, HTTPException, status
from sqlalchemy import func, select, update
from sqlalchemy.orm import Session, sessionmaker

from app import lifecycle, realtime
from app.auth import current_user
from app.config import settings
from app.db import get_db, get_session_factory, utcnow
from app.judging import judge_match
from app.llm import LLMClient, executor_settings, get_llm
from app.models import CaseResult, InjectionFlag, JudgeCall, Match, MatchPlayer, Task, User
from app.routers.tasks import prompt_limit, task_detail
from app.schemas import (
    CaseResultOut,
    CreateMatch,
    DraftPrompt,
    JudgeCallOut,
    MatchCreated,
    MatchOut,
    Opponent,
    SubmitPrompt,
)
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
                submitted_at=utcnow(),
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
    if lifecycle.past_deadline(match):
        raise HTTPException(status.HTTP_409_CONFLICT, "the deadline has passed")

    # Every submit spends shared NRP capacity, so cap it per user (plans/13 T6). Counted in the DB, not memory.
    hour_ago = utcnow() - timedelta(hours=1)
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

    # Conditional on "not yet submitted", so a double click can't overwrite the first submission.
    saved = db.execute(
        update(MatchPlayer)
        .where(MatchPlayer.match_id == match_id, MatchPlayer.user_id == user.id, MatchPlayer.submitted_at.is_(None))
        .values(prompt_text=body.prompt, prompt_chars=len(body.prompt), submitted_at=utcnow())
    ).rowcount
    if not saved:
        db.rollback()
        raise HTTPException(status.HTTP_409_CONFLICT, "already submitted")
    # Only *that* they submitted, never what (plans/13 T5).
    others = [u for u in lifecycle.human_ids(db, match_id) if u != user.id]
    realtime.emit(db, others, {"type": "opponent_submitted", "match_id": match_id})
    db.commit()

    # Re-check in a fresh transaction: if two players submit at once, whoever sees both submissions moves the
    # match to judging, and the conditional transition means only one of them does (plans/07).
    if lifecycle.start_judging_if_ready(db, match_id):
        db.commit()
        background.add_task(judge_match, match_id, session_factory, llm)
        return MatchCreated(id=match_id, status="judging")
    db.commit()
    return MatchCreated(id=match_id, status="writing")


@router.put("/{match_id}/draft", status_code=status.HTTP_204_NO_CONTENT)
def save_draft(
    match_id: int, body: DraftPrompt, user: User = Depends(current_user), db: Session = Depends(get_db)
) -> None:
    """Autosave (plans/07). The deadline sweeper auto-submits the latest draft, so closing the tab at 4:59
    is not a forfeit."""
    match, player = _player_match(db, match_id, user)
    if player.submitted_at is not None or match.status != "writing":
        raise HTTPException(status.HTTP_409_CONFLICT, "already submitted")
    if lifecycle.past_deadline(match):
        raise HTTPException(status.HTTP_409_CONFLICT, "the deadline has passed")
    limit = prompt_limit(match.task)
    if len(body.prompt) > limit:
        raise HTTPException(status.HTTP_422_UNPROCESSABLE_ENTITY, f"prompt is over this task's {limit}-character limit")
    db.execute(
        update(MatchPlayer)
        .where(MatchPlayer.match_id == match_id, MatchPlayer.user_id == user.id, MatchPlayer.submitted_at.is_(None))
        .values(prompt_text=body.prompt)
    )
    db.commit()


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

        # Practice and creative reveal expected outputs after judging; ranked does not, so the bank stays
        # usable for later matches (plans/07).
        reveal = match.mode != "ranked"
        results = [
            CaseResultOut(
                case_number=i + 1,
                input=r.case.input,
                expected=r.case.expected if reveal else "",
                output=r.executor_output,
                score=r.score,
                error=r.error,
                latency_ms=r.latency_ms,
                opponent_score=opponent_rows[r.case_id].score if r.case_id in opponent_rows else None,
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
        opponent_score=opponent.final_score if opponent and done else None,
        opponent_prompt=opponent.prompt_text if opponent and match.status in lifecycle.FINAL else None,
        decided_by=match.decided_by,
        elo_delta=player.elo_delta,
        new_rating=player.rating_before + player.elo_delta if player.elo_delta is not None else None,
        opponent=Opponent(username=opponent.user.username, is_bot=opponent.user.is_bot, rating=opponent.user.rating)
        if opponent
        else None,
        results=results,
        deadline=match.deadline,
        server_time=utcnow(),
        submitted=player.submitted_at is not None,
        auto_submitted=player.auto_submitted,
        # Only whether they submitted, never what (plans/13 T5).
        opponent_submitted=opponent.submitted_at is not None if opponent else None,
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
