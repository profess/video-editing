"""WebSocket (plans/10, plans/13 T5/T12): auth, rooms, masked live drafts, push events, and no prompt leaks."""

import random
import string
from datetime import timedelta

import pytest
from fastapi.testclient import TestClient
from sqlalchemy.orm import Session
from starlette.websockets import WebSocketDisconnect

from app import matchmaking
from app.config import settings
from app.db import utcnow
from app.models import Match, MatchPlayer
from app.realtime import bot_visible_draft, mask
from app.routers import ws as ws_router
from tests.conftest import register
from tests.test_lifecycle import _duel


@pytest.fixture(autouse=True)
def clean_drafts():
    ws_router.DRAFTS.clear()
    ws_router.PERSISTED.clear()
    yield
    ws_router.DRAFTS.clear()
    ws_router.PERSISTED.clear()


def _token(headers: dict) -> str:
    return headers["Authorization"].removeprefix("Bearer ")


def _open(client: TestClient, headers: dict):
    ws = client.websocket_connect("/api/ws")
    sock = ws.__enter__()
    sock.send_json({"type": "auth", "token": _token(headers)})
    assert sock.receive_json() == {"type": "ready"}
    return ws, sock


def _drain(sock) -> list[dict]:
    """Everything the server sent before our ping was answered (no blocking on missing events)."""
    sock.send_json({"type": "ping"})
    frames = []
    while (msg := sock.receive_json())["type"] != "pong":
        frames.append(msg)
    return frames


@pytest.fixture
def duel(client: TestClient, db: Session):
    alice, bob = register(client, "alice"), register(client, "bob")
    return _duel(db, "alice", "bob"), alice, bob


# --- auth -----------------------------------------------------------------------------------------------------


@pytest.mark.parametrize("first", [{"type": "hello"}, {"type": "auth", "token": "not-a-jwt"}, {"type": "auth"}])
def test_unauthenticated_socket_is_closed_4401(client: TestClient, first: dict) -> None:
    with client.websocket_connect("/api/ws") as sock:
        sock.send_json(first)
        with pytest.raises(WebSocketDisconnect) as closed:
            sock.receive_json()
    assert closed.value.code == 4401


def test_auth_timeout_closes_4401(client: TestClient, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(settings, "ws_auth_timeout_s", 0.05)
    with client.websocket_connect("/api/ws") as sock, pytest.raises(WebSocketDisconnect) as closed:
        sock.receive_json()
    assert closed.value.code == 4401


def test_socket_limit_per_user(client: TestClient, auth: dict, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(settings, "ws_max_sockets_per_user", 1)
    first, _ = _open(client, auth)
    with client.websocket_connect("/api/ws") as extra:
        extra.send_json({"type": "auth", "token": _token(auth)})
        with pytest.raises(WebSocketDisconnect) as closed:
            extra.receive_json()
    assert closed.value.code == 4429
    first.__exit__(None, None, None)


# --- rooms and drafts -----------------------------------------------------------------------------------------


def test_cannot_join_someone_elses_match(client: TestClient, duel) -> None:
    match_id, _, _ = duel
    carol = register(client, "carol")
    ctx, sock = _open(client, carol)
    sock.send_json({"type": "join_match", "match_id": match_id})
    assert sock.receive_json() == {"type": "error", "code": "not_in_match"}
    ctx.__exit__(None, None, None)


def test_snapshot_on_join(client: TestClient, duel) -> None:
    match_id, alice, _ = duel
    ctx, sock = _open(client, alice)
    sock.send_json({"type": "join_match", "match_id": match_id})
    snap = sock.receive_json()
    assert snap["type"] == "match_snapshot" and snap["status"] == "writing"
    assert snap["deadline"] and snap["server_time"] < snap["deadline"]
    assert snap["you"] == {"submitted": False}
    assert snap["opponent"]["submitted"] is False
    ctx.__exit__(None, None, None)


def test_draft_reaches_the_opponent_masked_and_is_saved(client: TestClient, duel, db: Session) -> None:
    match_id, alice, bob = duel
    a_ctx, a = _open(client, alice)
    b_ctx, b = _open(client, bob)
    for sock in (a, b):
        sock.send_json({"type": "join_match", "match_id": match_id})
        sock.receive_json()

    text = "Return JSON only.\nKeep units: Apt 4B"
    a.send_json({"type": "draft", "match_id": match_id, "text": text, "rev": 1})
    assert _drain(a) == []  # no echo, no error
    [event] = _drain(b)
    assert event == {
        "type": "opponent_draft",
        "match_id": match_id,
        "view": {"masked": mask(text), "chars": len(text), "lines": 2},
        "typing": True,
    }
    assert set(event["view"]["masked"]) <= {"•", " ", "\n"}
    db.expire_all()
    alice_row = next(p for p in db.get(Match, match_id).players if p.user.username == "alice")
    assert alice_row.prompt_text == text and alice_row.submitted_at is None  # the sweeper can auto-submit it
    a_ctx.__exit__(None, None, None)
    b_ctx.__exit__(None, None, None)


def test_mask_never_keeps_a_visible_character() -> None:
    rng = random.Random(3)
    alphabet = string.printable + "éü€—✓日本"
    for _ in range(500):
        text = "".join(rng.choice(alphabet) for _ in range(rng.randint(0, 80)))
        masked = mask(text)
        assert len(masked) == len(text)
        assert all(m == "•" if not c.isspace() else m == c for c, m in zip(text, masked, strict=True))


def test_draft_rules_on_the_socket(client: TestClient, duel, monkeypatch: pytest.MonkeyPatch) -> None:
    match_id, alice, _ = duel
    ctx, a = _open(client, alice)
    a.send_json({"type": "draft", "match_id": match_id, "text": "x", "rev": 1})
    assert a.receive_json() == {"type": "error", "code": "bad_draft"}  # must join first
    a.send_json({"type": "join_match", "match_id": match_id})
    a.receive_json()

    a.send_json({"type": "draft", "match_id": match_id, "text": "x" * 401, "rev": 1})
    assert a.receive_json() == {"type": "error", "code": "too_long"}
    a.send_json({"type": "draft", "match_id": match_id, "text": "new", "rev": 5})
    a.send_json({"type": "draft", "match_id": match_id, "text": "stale", "rev": 4})
    assert _drain(a) == []
    assert ws_router.DRAFTS[(match_id, a_id(client, alice))] == (5, "new")

    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "final"}, headers=alice)
    a.send_json({"type": "draft", "match_id": match_id, "text": "late", "rev": 6})
    assert {"type": "error", "code": "not_writing"} in _drain(a)
    ctx.__exit__(None, None, None)


def a_id(client: TestClient, headers: dict) -> int:
    return client.get("/api/auth/me", headers=headers).json()["id"]


def test_draft_flood_is_rate_limited(client: TestClient, duel) -> None:
    match_id, alice, _ = duel
    ctx, a = _open(client, alice)
    a.send_json({"type": "join_match", "match_id": match_id})
    a.receive_json()
    for rev in range(1, 30):
        a.send_json({"type": "draft", "match_id": match_id, "text": f"d{rev}", "rev": rev})
    assert {"type": "error", "code": "rate_limited"} in _drain(a)
    ctx.__exit__(None, None, None)


# --- push events and the no-leak guarantee --------------------------------------------------------------------


def test_full_match_events_and_no_plaintext_leak(client: TestClient, duel) -> None:
    match_id, alice, bob = duel
    secret = "zebra quokka marmalade octopus lighthouse"
    a_ctx, a = _open(client, alice)
    b_ctx, b = _open(client, bob)
    for sock in (a, b):
        sock.send_json({"type": "join_match", "match_id": match_id})
        sock.receive_json()

    a.send_json({"type": "draft", "match_id": match_id, "text": secret[:20], "rev": 1})
    a.send_json({"type": "draft", "match_id": match_id, "text": secret, "rev": 2})
    seen = _drain(b)
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": secret}, headers=alice)
    seen += _drain(b)
    assert {"type": "opponent_submitted", "match_id": match_id} in seen
    client.post(f"/api/matches/{match_id}/submit", json={"prompt": "bob's prompt"}, headers=bob)
    seen += _drain(b)

    kinds = [e["type"] for e in seen]
    assert "opponent_draft" in kinds and {"type": "status", "match_id": match_id, "status": "judging"} in seen
    progress = [e for e in seen if e["type"] == "case_progress"]
    assert progress and {e["side"] for e in progress} == {"you", "opponent"}
    assert progress[-1]["done"] == progress[-1]["total"]
    assert {"type": "status", "match_id": match_id, "status": "complete"} in seen

    # plans/13 T5: no 8-character run of alice's prompt in anything bob received before the match ended.
    frames = " ".join(str(e) for e in seen)
    assert not any(secret[i : i + 8] in frames for i in range(len(secret) - 7))
    a_ctx.__exit__(None, None, None)
    b_ctx.__exit__(None, None, None)


def test_match_found_is_pushed(client: TestClient, auth: dict, db: Session) -> None:
    ctx, sock = _open(client, auth)
    client.post("/api/queue", headers=auth)
    [match_id] = matchmaking.tick(db, now=utcnow() + timedelta(seconds=settings.bot_wait_s + 1))
    assert {"type": "match_found", "match_id": match_id} in _drain(sock)
    ctx.__exit__(None, None, None)


# --- bots typing ----------------------------------------------------------------------------------------------


def test_bot_draft_grows_with_time_and_is_complete_at_finish() -> None:
    start = utcnow()
    finish = start + timedelta(seconds=100)
    prompt = "Output raw JSON only. Keep the unit identifier."
    lengths = [len(bot_visible_draft(prompt, start, finish, start + timedelta(seconds=s))) for s in range(0, 121, 5)]
    assert lengths == sorted(lengths) and lengths[0] == 0 and lengths[-1] == len(prompt)
    assert bot_visible_draft(prompt, start, finish, start + timedelta(seconds=50)) == prompt[: len(prompt) // 2 + 1]


def test_bot_typing_is_pushed_masked(client: TestClient, auth: dict, db: Session) -> None:
    client.post("/api/queue", headers=auth)
    [match_id] = matchmaking.tick(db, now=utcnow() + timedelta(seconds=settings.bot_wait_s + 1))
    bot = next(p for p in db.get(Match, match_id).players if p.user.is_bot)
    # Pretend the bot is halfway through typing.
    match = db.get(Match, match_id)
    match.started_at = utcnow() - timedelta(seconds=50)
    db.get(MatchPlayer, (match_id, bot.user_id)).bot_finish_at = utcnow() + timedelta(seconds=50)
    db.commit()

    ctx, sock = _open(client, auth)
    ws_router.bot_draft_updates(db)
    [event] = [e for e in _drain(sock) if e["type"] == "opponent_draft"]
    assert 0 < event["view"]["chars"] < len(bot.prompt_text)
    assert set(event["view"]["masked"]) <= {"•", " ", "\n"}
    ctx.__exit__(None, None, None)
