"""GET /api/ws (plans/10). The only game action on the socket is draft streaming; submits, queueing, and
everything else stay on REST so authorization lives in one place."""

import asyncio
import json
import logging
import time

from fastapi import APIRouter, Depends, WebSocket, WebSocketDisconnect
from sqlalchemy import select, update
from sqlalchemy.orm import Session, sessionmaker
from starlette.concurrency import run_in_threadpool

from app import lifecycle
from app.auth import user_from_token
from app.config import settings
from app.db import get_session_factory, utcnow
from app.models import Match, MatchPlayer
from app.realtime import bot_visible_draft, draft_view, hub
from app.routers.tasks import prompt_limit

log = logging.getLogger(__name__)
router = APIRouter()

# Latest streamed draft per (match, user), and when it was last written to the DB. The DB copy is what the
# deadline sweeper auto-submits, so it's written at most every few seconds and on disconnect (plans/07, 10).
DRAFTS: dict[tuple[int, int], tuple[int, str]] = {}  # -> (rev, text)
PERSISTED: dict[tuple[int, int], float] = {}


class Closed(Exception):
    pass


def draft_event(match_id: int, text: str) -> dict:
    return {"type": "opponent_draft", "match_id": match_id, "view": draft_view(text), "typing": True}


def _opponent_view(db: Session, match: Match, me: int) -> tuple[int | None, dict | None, bool | None]:
    other = next((p for p in match.players if p.user_id != me), None)
    if other is None:
        return None, None, None
    if other.user.is_bot and other.bot_finish_at is not None:
        text = bot_visible_draft(other.prompt_text or "", match.started_at, other.bot_finish_at, utcnow())
    else:
        text = DRAFTS.get((match.id, other.user_id), (0, other.prompt_text or ""))[1]
    return other.user_id, draft_view(text), other.submitted_at is not None


def snapshot(factory: sessionmaker, match_id: int, user_id: int) -> dict | None:
    with factory() as db:
        player = db.get(MatchPlayer, (match_id, user_id))
        if player is None:
            return None
        match = player.match
        _, view, opp_submitted = _opponent_view(db, match, user_id)
        return {
            "type": "match_snapshot",
            "match_id": match_id,
            "status": match.status,
            "server_time": utcnow().isoformat(),
            "deadline": match.deadline.isoformat() if match.deadline else None,
            "you": {"submitted": player.submitted_at is not None},
            "opponent": {"view": view, "submitted": opp_submitted},
        }


def save_draft(factory: sessionmaker, match_id: int, user_id: int, text: str) -> tuple[str | None, list[int]]:
    """Validate a streamed draft. Returns (error code or None, opponents to notify)."""
    with factory() as db:
        player = db.get(MatchPlayer, (match_id, user_id))
        if player is None:
            return "not_in_match", []
        match = player.match
        if match.status != "writing" or player.submitted_at is not None or lifecycle.past_deadline(match):
            return "not_writing", []
        if len(text) > prompt_limit(match.task):
            return "too_long", []
        key = (match_id, user_id)
        now = time.monotonic()
        if now - PERSISTED.get(key, 0.0) >= settings.ws_draft_persist_s:
            _persist(db, match_id, user_id, text)
            PERSISTED[key] = now
        return None, [p.user_id for p in match.players if p.user_id != user_id and not p.user.is_bot]


def _persist(db: Session, match_id: int, user_id: int, text: str) -> None:
    db.execute(
        update(MatchPlayer)
        .where(MatchPlayer.match_id == match_id, MatchPlayer.user_id == user_id, MatchPlayer.submitted_at.is_(None))
        .values(prompt_text=text)
    )
    db.commit()


def flush_drafts(factory: sessionmaker, user_id: int, match_ids: set[int]) -> None:
    with factory() as db:
        for match_id in match_ids:
            entry = DRAFTS.get((match_id, user_id))
            if entry is not None:
                _persist(db, match_id, user_id, entry[1])


async def _receive(ws: WebSocket, timeout: float) -> dict:
    try:
        raw = await asyncio.wait_for(ws.receive_text(), timeout=timeout)
        msg = json.loads(raw)
    except (TimeoutError, WebSocketDisconnect, json.JSONDecodeError) as e:
        raise Closed from e
    if not isinstance(msg, dict):
        raise Closed
    return msg


@router.websocket("/api/ws")
async def ws_endpoint(ws: WebSocket, factory: sessionmaker = Depends(get_session_factory)) -> None:
    await ws.accept()
    # The token comes as the first message, not in the URL, so it never lands in proxy logs (plans/13 T12).
    try:
        first = await _receive(ws, settings.ws_auth_timeout_s)
    except Closed:
        await ws.close(code=4401)
        return

    def authenticate() -> int | None:
        with factory() as db:
            user = user_from_token(db, first.get("token") if first.get("type") == "auth" else None)
            return user.id if user else None

    user_id = await run_in_threadpool(authenticate)
    if user_id is None:
        await ws.close(code=4401)
        return
    if len(hub.sockets.get(user_id, ())) >= settings.ws_max_sockets_per_user:
        await ws.close(code=4429)
        return

    hub.add(user_id, ws)
    joined: set[int] = set()
    allowance, last = settings.ws_drafts_per_s, time.monotonic()
    await ws.send_json({"type": "ready"})
    try:
        while True:
            msg = await _receive(ws, settings.ws_idle_timeout_s)
            kind = msg.get("type")
            if kind == "ping":
                await ws.send_json({"type": "pong"})
            elif kind == "join_match":
                match_id = msg.get("match_id")
                snap = None
                if isinstance(match_id, int):
                    snap = await run_in_threadpool(snapshot, factory, match_id, user_id)
                if snap is None:
                    await ws.send_json({"type": "error", "code": "not_in_match"})
                else:
                    joined.add(match_id)
                    await ws.send_json(snap)
            elif kind == "draft":
                # Token bucket: at most ws_drafts_per_s drafts per second per connection (plans/13 T12).
                now = time.monotonic()
                allowance = min(settings.ws_drafts_per_s, allowance + (now - last) * settings.ws_drafts_per_s)
                last = now
                if allowance < 1:
                    await ws.send_json({"type": "error", "code": "rate_limited"})
                    continue
                allowance -= 1
                match_id, text, rev = msg.get("match_id"), msg.get("text"), msg.get("rev")
                if match_id not in joined or not isinstance(text, str) or not isinstance(rev, int):
                    await ws.send_json({"type": "error", "code": "bad_draft"})
                    continue
                if rev <= DRAFTS.get((match_id, user_id), (-1, ""))[0]:
                    continue  # stale or replayed
                error, opponents = await run_in_threadpool(save_draft, factory, match_id, user_id, text)
                if error:
                    await ws.send_json({"type": "error", "code": error})
                    continue
                DRAFTS[(match_id, user_id)] = (rev, text)
                hub.publish(opponents, draft_event(match_id, text))
            else:
                await ws.send_json({"type": "error", "code": "unknown_type"})
    except Closed:
        pass
    finally:
        hub.remove(user_id, ws)
        if joined:
            await run_in_threadpool(flush_drafts, factory, user_id, joined)


def bot_draft_updates(db: Session) -> None:
    """Called by the background loop each tick: push each typing bot's masked draft to its human opponent."""
    now = utcnow()
    rows = db.execute(
        select(MatchPlayer, Match)
        .join(Match, Match.id == MatchPlayer.match_id)
        .where(Match.status == "writing", MatchPlayer.bot_finish_at.is_not(None), MatchPlayer.submitted_at.is_(None))
    ).all()
    for bot, match in rows:
        humans = [p.user_id for p in match.players if p.user_id != bot.user_id and hub.connected(p.user_id)]
        if humans:
            text = bot_visible_draft(bot.prompt_text or "", match.started_at, bot.bot_finish_at, now)
            hub.publish(humans, draft_event(match.id, text))
