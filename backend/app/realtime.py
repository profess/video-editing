"""WebSocket hub (plans/10): match rooms, live masked drafts, and push events.

Events carry ids, counts, and masked text only; clients re-fetch real state over REST. Code that changes state
queues events on the DB session (`emit`), and they are delivered only after that transaction commits, so a
client never re-fetches before the change is visible. One process, one hub (plans/04).
"""

import asyncio
import logging
import math
import re
from collections import defaultdict
from datetime import datetime

from fastapi import WebSocket
from sqlalchemy import event
from sqlalchemy.orm import Session

log = logging.getLogger(__name__)

_WHITESPACE = re.compile(r"\s")


def mask(text: str) -> str:
    """Every non-whitespace character becomes •, so the shape and length of a prompt are visible but not its
    words. Done on the server: the opponent's plaintext never reaches the browser before the match ends
    (plans/13 T5)."""
    return "".join(ch if _WHITESPACE.match(ch) else "•" for ch in text)


def draft_view(text: str) -> dict:
    return {"masked": mask(text), "chars": len(text), "lines": text.count("\n") + 1 if text else 0}


def bot_visible_draft(prompt: str, started_at: datetime, finish_at: datetime, now: datetime) -> str:
    """How much of its prompt a bot has "typed" by `now`: proportional to elapsed time (plans/16 §6). A pure
    function of time, so a restart can't strand a bot mid-word."""
    total = (finish_at - started_at).total_seconds()
    if total <= 0 or now >= finish_at:
        return prompt
    share = max(0.0, (now - started_at).total_seconds() / total)
    return prompt[: math.ceil(len(prompt) * share)]


class Hub:
    def __init__(self) -> None:
        self.sockets: dict[int, set[WebSocket]] = defaultdict(set)
        self.loop: asyncio.AbstractEventLoop | None = None

    def bind(self, loop: asyncio.AbstractEventLoop) -> None:
        self.loop = loop

    def add(self, user_id: int, ws: WebSocket) -> None:
        self.sockets[user_id].add(ws)

    def remove(self, user_id: int, ws: WebSocket) -> None:
        self.sockets[user_id].discard(ws)
        if not self.sockets[user_id]:
            del self.sockets[user_id]

    def connected(self, user_id: int) -> bool:
        return user_id in self.sockets

    async def _send(self, user_id: int, payload: dict) -> None:
        for ws in list(self.sockets.get(user_id, ())):
            try:
                await ws.send_json(payload)
            except Exception:  # a dead socket is cleaned up by its own receive loop
                log.debug("send to user %s failed", user_id)

    def publish(self, user_ids, payload: dict) -> None:
        """Thread-safe: callable from sync endpoints (threadpool), the background loop, or async code. Users
        without a socket simply miss the event; polling covers them (plans/10)."""
        if self.loop is None or self.loop.is_closed():
            return
        for user_id in set(user_ids):
            if user_id in self.sockets:
                self.loop.call_soon_threadsafe(lambda u=user_id: asyncio.ensure_future(self._send(u, payload)))


hub = Hub()


def emit(db: Session, user_ids, payload: dict) -> None:
    """Queue an event to send once `db` commits (dropped on rollback)."""
    db.info.setdefault("ws_events", []).append((list(user_ids), payload))


@event.listens_for(Session, "after_commit")
def _flush_events(session: Session) -> None:
    for user_ids, payload in session.info.pop("ws_events", []):
        hub.publish(user_ids, payload)


@event.listens_for(Session, "after_rollback")
def _drop_events(session: Session) -> None:
    session.info.pop("ws_events", None)
