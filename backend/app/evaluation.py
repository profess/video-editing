"""Evaluation metrics over recorded data (plans/14). Pure reads of the database, so every number is reproducible
from what the app stored; nothing here calls an LLM. E1/E2/E8 come from their own live harnesses (task gate,
injection eval) and are referenced by the report."""

import statistics
from collections import Counter, defaultdict

from sqlalchemy import func, select
from sqlalchemy.orm import Session

from app.models import CaseResult, EvalLabel, GenerationRun, LLMCall, Match, MatchPlayer, User


def _pct(values: list[float], q: float) -> float | None:
    if not values:
        return None
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(q * len(ordered)))]


def _system_winner(db: Session, label: EvalLabel) -> str | None:
    """What the system decided, in the label's A/B terms."""
    if label.kind == "ranked":
        result = db.scalar(
            select(MatchPlayer.result).where(
                MatchPlayer.match_id == label.match_id, MatchPlayer.user_id == label.a_user_id
            )
        )
    else:
        result = db.scalar(
            select(CaseResult.verdict).where(
                CaseResult.match_id == label.match_id,
                CaseResult.user_id == label.a_user_id,
                CaseResult.case_id == label.case_id,
            )
        )
    return {"win": "A", "loss": "B", "draw": "tie", "tie": "tie"}.get(result or "")


def label_agreement(db: Session, kind: str) -> dict:
    """E5 (ranked) / E6 (creative): system vs human, and human vs human as the ceiling."""
    labels = list(db.scalars(select(EvalLabel).where(EvalLabel.kind == kind)))
    vs_system = [(label.winner, _system_winner(db, label)) for label in labels]
    vs_system = [(h, s) for h, s in vs_system if s is not None]
    by_item: dict[tuple[int, int], list[EvalLabel]] = defaultdict(list)
    for label in labels:
        by_item[(label.match_id, label.case_id)].append(label)
    pairs = []
    for group in by_item.values():
        for i in range(len(group)):
            for j in range(i + 1, len(group)):
                # Two labelers may have seen the sides in different orders; compare in player terms.
                def player(lbl: EvalLabel) -> int | None:
                    return {"A": lbl.a_user_id, "B": lbl.b_user_id}.get(lbl.winner)

                pairs.append(player(group[i]) == player(group[j]))
    return {
        "labels": len(labels),
        "labelers": len({label.labeler_id for label in labels}),
        "system_agreement": round(sum(h == s for h, s in vs_system) / len(vs_system), 3) if vs_system else None,
        "human_agreement": round(sum(pairs) / len(pairs), 3) if pairs else None,
        "human_pairs": len(pairs),
    }


def position_bias(db: Session) -> dict:
    """E7: share of judged creative cases where the AB and BA verdicts disagreed (and became ties)."""
    rows = db.execute(
        select(CaseResult.match_id, CaseResult.case_id, CaseResult.decided_by)
        .join(Match, Match.id == CaseResult.match_id)
        .where(Match.mode == "creative", CaseResult.decided_by.in_(("judge", "position_bias")))
        .distinct()
    ).all()
    cases = {(m, c): d for m, c, d in rows}
    biased = sum(d == "position_bias" for d in cases.values())
    rate = round(biased / len(cases), 3) if cases else None
    return {"judged_cases": len(cases), "position_bias": biased, "rate": rate}


def generation(db: Session) -> dict:
    """E3: generation acceptance rate and why runs failed."""
    runs = list(db.scalars(select(GenerationRun).where(GenerationRun.outcome != "running")))
    checks = [r.details["cross_check"] for r in runs if r.details.get("cross_check")]
    kept = [c["kept"] / c["inputs"] for c in checks]
    return {
        "runs": len(runs),
        "accepted": sum(r.outcome == "accepted" for r in runs),
        "by_outcome": dict(Counter(r.outcome for r in runs)),
        "reasons": dict(Counter((r.reason or "").split(":")[0] for r in runs if r.outcome != "accepted")),
        "mean_kept_share": round(statistics.fmean(kept), 3) if kept else None,
        "mean_tool_calls": round(statistics.fmean(r.tool_calls for r in runs), 1) if runs else None,
    }


def bot_calibration(db: Session) -> dict:
    """E9: humans' score against each bot. Calibrated bots mean bronze is beaten most and gold least."""
    out = {}
    for bot in db.scalars(select(User).where(User.bot_level.is_not(None)).order_by(User.rating)):
        bot_matches = select(MatchPlayer.match_id).where(MatchPlayer.user_id == bot.id)
        results = db.scalars(
            select(MatchPlayer.result)
            .join(Match, Match.id == MatchPlayer.match_id)
            .where(MatchPlayer.match_id.in_(bot_matches), MatchPlayer.user_id != bot.id)
            .where(Match.mode == "ranked", Match.status.in_(("complete", "forfeit")))
        ).all()
        score = [{"win": 1.0, "draw": 0.5, "loss": 0.0}[r] for r in results if r]
        out[bot.username] = {
            "games": len(score),
            "human_score": round(statistics.fmean(score), 3) if score else None,
        }
    scores = [v["human_score"] for v in out.values()]
    out["ordering_holds"] = None if None in scores else all(a >= b for a, b in zip(scores, scores[1:], strict=False))
    return out


def ops(db: Session) -> dict:
    """E10: judging latency and tokens per match, and provider error rates by role."""
    latency: dict[str, list[float]] = defaultdict(list)
    for mode, started, done in db.execute(
        select(Match.mode, Match.judging_started_at, Match.completed_at).where(
            Match.status == "complete", Match.judging_started_at.is_not(None), Match.completed_at.is_not(None)
        )
    ):
        latency[mode].append((done - started).total_seconds())
    tokens = [
        float(t)
        for (t,) in db.execute(
            select(
                func.sum(func.coalesce(CaseResult.input_tokens, 0) + func.coalesce(CaseResult.output_tokens, 0))
            ).group_by(CaseResult.match_id)
        )
    ]
    calls = db.execute(select(LLMCall.role, func.count(), func.count(LLMCall.error)).group_by(LLMCall.role)).all()
    return {
        "judging_seconds": {
            mode: {"matches": len(v), "p50": round(_pct(v, 0.5), 1), "p95": round(_pct(v, 0.95), 1)}
            for mode, v in latency.items()
        },
        "tokens_per_match": {"matches": len(tokens), "p50": _pct(tokens, 0.5), "p95": _pct(tokens, 0.95)},
        "llm_calls": {role: {"calls": n, "error_rate": round(int(errors) / n, 3)} for role, n, errors in calls},
    }
