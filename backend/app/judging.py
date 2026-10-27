"""Runs a submitted match: executor over every hidden case, deterministic scoring, persistence (plans/05)."""

import asyncio
import logging
from datetime import UTC, datetime

from sqlalchemy import select, update
from sqlalchemy.orm import Session, sessionmaker

from app import checkers
from app.llm import LLMClient, Role
from app.models import CaseResult, Match, MatchPlayer, TaskCase

log = logging.getLogger(__name__)

# If at least this share of a player's cases error out, the match is our failure, not theirs.
FAILED_SHARE = 0.5


async def judge_match(match_id: int, session_factory: sessionmaker, llm: LLMClient) -> None:
    with session_factory() as db:
        match = db.get(Match, match_id)
        if match is None or match.status != "judging":
            return
        players = [p for p in match.players if p.prompt_text is not None]
        cases = list(db.scalars(select(TaskCase).where(TaskCase.task_id == match.task_id, TaskCase.is_hidden)))
        done = {(r.user_id, r.case_id) for r in db.scalars(select(CaseResult).where(CaseResult.match_id == match_id))}
        settings = match.executor_settings

    # Skip cases already scored, so re-running a half-finished match doesn't duplicate work.
    jobs = [(p, c) for c in cases for p in players if (p.user_id, c.id) not in done]
    results = await asyncio.gather(*(llm.chat(Role.EXECUTOR, p.prompt_text, c.input, settings) for p, c in jobs))

    with session_factory() as db:
        for (player, case), res in zip(jobs, results, strict=True):
            db.add(
                CaseResult(
                    match_id=match_id,
                    user_id=player.user_id,
                    case_id=case.id,
                    executor_output=res.text,
                    score=checkers.score(case.checker, res.text, case.expected) if res.text is not None else 0.0,
                    error=res.error,
                    latency_ms=res.latency_ms,
                    input_tokens=res.input_tokens,
                    output_tokens=res.output_tokens,
                )
            )
        db.flush()
        _finalize(db, match_id)
        db.commit()


def _finalize(db: Session, match_id: int) -> None:
    rows = list(db.scalars(select(CaseResult).where(CaseResult.match_id == match_id)))
    by_user: dict[int, list[CaseResult]] = {}
    for r in rows:
        by_user.setdefault(r.user_id, []).append(r)

    failed = any(sum(r.error is not None for r in rs) >= FAILED_SHARE * len(rs) for rs in by_user.values())
    new_status = "judge_failed" if failed or not by_user else "complete"

    for user_id, rs in by_user.items():
        mean = sum(r.score for r in rs) / len(rs)
        db.execute(
            update(MatchPlayer)
            .where(MatchPlayer.match_id == match_id, MatchPlayer.user_id == user_id)
            .values(final_score=None if new_status == "judge_failed" else mean)
        )
    # Conditional update: only the first finisher transitions the match.
    db.execute(
        update(Match)
        .where(Match.id == match_id, Match.status == "judging")
        .values(status=new_status, completed_at=datetime.now(UTC))
    )
    log.info("match %s -> %s", match_id, new_status)
