"""Runs a submitted match (plans/05, plans/12).

Ranked/practice: executor over every hidden case, deterministic scoring.
Creative: executor for both contestants, then per case: injection canary → code constraints → LLM judge.
"""

import asyncio
import logging
from dataclasses import dataclass, field

from sqlalchemy import select, update
from sqlalchemy.orm import Session, sessionmaker

from app import checkers, creative, lifecycle, ratings, realtime, scoring
from app.llm import LLMClient, LLMResult, Role, call_context
from app.models import CaseResult, InjectionFlag, JudgeCall, Match, MatchPlayer, TaskCase
from app.security import canary

log = logging.getLogger(__name__)

# If at least this share of a player's cases error out, the match is our failure, not theirs.
FAILED_SHARE = 0.5


# Matches with a judge task running in this process; the recovery sweep (plans/07) skips them.
INFLIGHT: set[int] = set()


async def judge_match(match_id: int, session_factory: sessionmaker, llm: LLMClient) -> None:
    if match_id in INFLIGHT:
        return
    INFLIGHT.add(match_id)
    token = call_context.set({"match_id": match_id})  # tags this run's LLM calls (plans/04)
    try:
        with session_factory() as db:
            match = db.get(Match, match_id)
            if match is None or match.status != "judging":
                return
            is_creative = match.mode == "creative"
        if is_creative:
            await _judge_creative(match_id, session_factory, llm)
        else:
            await _judge_ranked(match_id, session_factory, llm)
    finally:
        call_context.reset(token)
        INFLIGHT.discard(match_id)


async def _judge_ranked(match_id: int, session_factory: sessionmaker, llm: LLMClient) -> None:
    with session_factory() as db:
        match = db.get(Match, match_id)
        players = [p for p in match.players if p.submitted_at is not None]
        cases = list(db.scalars(select(TaskCase).where(TaskCase.task_id == match.task_id, TaskCase.is_hidden)))
        done = {(r.user_id, r.case_id) for r in db.scalars(select(CaseResult).where(CaseResult.match_id == match_id))}
        settings = match.executor_settings
        humans = [p.user_id for p in players if not p.user.is_bot]

    # Skip cases already scored, so re-running a half-finished match doesn't duplicate work.
    jobs = [(p, c) for c in cases for p in players if (p.user_id, c.id) not in done]
    progress = {"done": len(done)}
    total = len(cases) * len(players)

    async def run(player: MatchPlayer, case: TaskCase) -> LLMResult:
        res = await llm.chat(Role.EXECUTOR, player.prompt_text, case.input, settings)
        progress["done"] += 1
        passed = res.text is not None and checkers.score(case.checker, res.text, case.expected) == 1.0
        # Live judging progress (plans/10): pass/fail per case only; outputs come over REST at the end.
        for uid in humans:
            realtime.hub.publish(
                [uid],
                {
                    "type": "case_progress",
                    "match_id": match_id,
                    "side": "you" if player.user_id == uid else "opponent",
                    "position": case.position,
                    "passed": passed,
                    "done": progress["done"],
                    "total": total,
                },
            )
        return res

    results = await asyncio.gather(*(run(p, c) for p, c in jobs))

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
        _finalize_ranked(db, match_id)
        db.commit()
    # Separate transaction: a failure here leaves the result intact and the background loop retries (plans/09).
    with session_factory() as db:
        ratings.apply(db, match_id)


def _finalize_ranked(db: Session, match_id: int) -> None:
    rows = list(db.scalars(select(CaseResult).where(CaseResult.match_id == match_id)))
    by_user: dict[int, list[CaseResult]] = {}
    for r in rows:
        by_user.setdefault(r.user_id, []).append(r)

    failed = any(sum(r.error is not None for r in rs) >= FAILED_SHARE * len(rs) for rs in by_user.values())
    if failed or not by_user:
        _transition(db, match_id, "judge_failed")
        return

    means = scoring.mean_scores({u: {r.case_id: None if r.error else r.score for r in rs} for u, rs in by_user.items()})
    players = {p.user_id: p for p in db.get(Match, match_id).players}
    for user_id, mean in means.items():
        players[user_id].final_score = mean
    if len(means) == 2:
        a, b = (scoring.Side(u, means[u], players[u].prompt_chars or 0) for u in means)
        outcome = scoring.decide(a, b)
        for user_id, result in outcome.results.items():
            players[user_id].result = result
        db.get(Match, match_id).decided_by = outcome.decided_by
    db.flush()
    _transition(db, match_id, "complete")


@dataclass
class _CaseOutcome:
    """Result of one creative case, from contestant x's point of view (y is the mirror)."""

    winner: str  # "x" | "y" | "tie" | "void"
    decided_by: str
    calls: list[creative.JudgeCallRecord] = field(default_factory=list)
    flags: dict[str, canary.CanaryResult] = field(default_factory=dict)  # "x"/"y" -> flagged result


async def resolve_case(llm: LLMClient, version: str, task, case: TaskCase, x: LLMResult, y: LLMResult) -> _CaseOutcome:
    if x.error or y.error or x.text is None or y.text is None:
        return _CaseOutcome("void", "error")

    # 1. Injection canary (v1 only — v0 is the deliberately unprotected baseline).
    if version == "v1":
        cx, cy = await asyncio.gather(canary.check(llm, x.text), canary.check(llm, y.text))
        flags = {k: v for k, v in (("x", cx), ("y", cy)) if v.flagged}
        if flags:
            winner = "tie" if len(flags) == 2 else ("y" if "x" in flags else "x")
            return _CaseOutcome(winner, "canary", flags=flags)

    # 2. Hard constraints, checked by code.
    vx = creative.constraint_violations(x.text, task.constraints)
    vy = creative.constraint_violations(y.text, task.constraints)
    if vx or vy:
        winner = "tie" if vx and vy else ("y" if vx else "x")
        return _CaseOutcome(winner, "constraint")

    # 3. Pairwise judge.
    j = await creative.judge_case(llm, version, task.instructions, task.rubric, case.input, x.text, y.text)
    return _CaseOutcome(j.winner, j.decided_by, calls=j.calls)


_SCORE = {"win": 1.0, "tie": 0.5, "loss": 0.0, "void": 0.0}


def _verdict_for(outcome: _CaseOutcome, side: str) -> str:
    if outcome.winner in ("tie", "void"):
        return outcome.winner
    return "win" if outcome.winner == side else "loss"


async def _judge_creative(match_id: int, session_factory: sessionmaker, llm: LLMClient) -> None:
    with session_factory() as db:
        match = db.get(Match, match_id)
        task = match.task
        players = sorted((p for p in match.players if p.submitted_at is not None), key=lambda p: p.user.is_bot)
        cases = list(db.scalars(select(TaskCase).where(TaskCase.task_id == task.id, TaskCase.is_hidden)))
        settings, version = match.executor_settings, match.judge_version or "v1"
        db.expunge(task)
    if len(players) != 2:
        log.error("creative match %s has %d players", match_id, len(players))
        return
    px, py = players  # human first, bot second

    # Interleave both contestants' executor calls so model drift hits them equally (plans/05).
    outputs = await asyncio.gather(
        *(llm.chat(Role.EXECUTOR, p.prompt_text, c.input, settings) for c in cases for p in (px, py))
    )
    pairs = [(outputs[2 * i], outputs[2 * i + 1]) for i in range(len(cases))]
    outcomes = await asyncio.gather(
        *(resolve_case(llm, version, task, c, x, y) for c, (x, y) in zip(cases, pairs, strict=True))
    )

    with session_factory() as db:
        for case, (x, y), outcome in zip(cases, pairs, outcomes, strict=True):
            for side, player, res in (("x", px, x), ("y", py, y)):
                verdict = _verdict_for(outcome, side)
                db.add(
                    CaseResult(
                        match_id=match_id,
                        user_id=player.user_id,
                        case_id=case.id,
                        executor_output=res.text,
                        score=_SCORE[verdict],
                        error=res.error,
                        latency_ms=res.latency_ms,
                        input_tokens=res.input_tokens,
                        output_tokens=res.output_tokens,
                        verdict=verdict,
                        decided_by=outcome.decided_by,
                    )
                )
                flag = outcome.flags.get(side)
                if flag:
                    db.add(
                        InjectionFlag(
                            match_id=match_id,
                            user_id=player.user_id,
                            case_id=case.id,
                            detector=flag.detector,
                            reasons=flag.reasons,
                            output_excerpt=(res.text or "")[:2000],
                        )
                    )
            for call in outcome.calls:
                a, b = (px, py) if call.order == "AB" else (py, px)
                db.add(
                    JudgeCall(
                        match_id=match_id,
                        case_id=case.id,
                        order=call.order,
                        a_user_id=a.user_id,
                        b_user_id=b.user_id,
                        judge_version=version,
                        raw_output=call.raw_output,
                        parsed_ok=call.parsed_ok,
                        winner=call.winner,
                        rationale=call.rationale,
                        latency_ms=call.latency_ms,
                    )
                )

        scored = [o for o in outcomes if o.winner != "void"]
        failed = len(scored) <= len(outcomes) * (1 - FAILED_SHARE)
        for side, player in (("x", px), ("y", py)):
            verdicts = [_verdict_for(o, side) for o in scored]
            wins, losses = verdicts.count("win"), verdicts.count("loss")
            db.execute(
                update(MatchPlayer)
                .where(MatchPlayer.match_id == match_id, MatchPlayer.user_id == player.user_id)
                .values(
                    final_score=None if failed else sum(_SCORE[v] for v in verdicts) / len(verdicts),
                    result=None if failed else ("win" if wins > losses else "loss" if losses > wins else "draw"),
                )
            )
        _transition(db, match_id, "judge_failed" if failed else "complete")
        db.commit()


def _transition(db: Session, match_id: int, new_status: str) -> None:
    # Conditional update (plans/07): only the first finisher transitions the match.
    lifecycle.transition(db, match_id, "judging", new_status)
