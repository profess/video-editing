"""The one background loop per process (plans/04, plans/07, plans/08): matchmaking, bot submissions, deadline
sweep, and recovery of matches whose judge task died."""

import asyncio
import logging
from collections.abc import Callable

from sqlalchemy.orm import sessionmaker

from app import lifecycle, matchmaking, ratings
from app.config import settings
from app.llm import CALL_LOG
from app.models import LLMCall
from app.routers.ws import bot_draft_updates

log = logging.getLogger(__name__)


def flush_call_log(db) -> int:
    """Write buffered LLM call records to llm_calls (plans/04). Returns how many were written."""
    rows = []
    while CALL_LOG:
        rows.append(CALL_LOG.popleft())
    if rows:
        db.add_all(LLMCall(**{k: v for k, v in r.items() if k in LLM_CALL_FIELDS}) for r in rows)
        db.commit()
    return len(rows)


LLM_CALL_FIELDS = {
    "role",
    "model",
    "match_id",
    "generation_run_id",
    "latency_ms",
    "input_tokens",
    "output_tokens",
    "error",
}


def run_once(session_factory: sessionmaker, start_judging: Callable[[int], None], inflight: set[int]) -> None:
    with session_factory() as db:
        flush_call_log(db)
        matchmaking.tick(db)
        for match_id in matchmaking.bot_submits(db) + lifecycle.sweep(db):
            start_judging(match_id)
        ratings.apply_pending(db)
        bot_draft_updates(db)  # forfeits, and any match whose post-judging rating step didn't run
        for match_id in lifecycle.stuck_judging(db, skip=inflight):
            log.warning("match %s stuck in judging; re-running", match_id)
            start_judging(match_id)


async def run_forever(session_factory: sessionmaker, start_judging: Callable[[int], None], inflight: set[int]) -> None:
    while True:
        try:
            run_once(session_factory, start_judging, inflight)
        except Exception:  # keep the loop alive; the next tick retries
            log.exception("background tick failed")
        await asyncio.sleep(settings.sweep_interval_s)
