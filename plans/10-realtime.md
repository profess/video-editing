# 10 — Real-time Updates

Parent: [00](00-high-level-plan.md) · Used by: [07](07-match-lifecycle.md), [08](08-matchmaking-ghosts-bots.md), [11](11-frontend.md)

## Decision

- **M2**: polling only (`GET /api/matches/{id}` every 1.5s while judging).
- **After M2**: one WebSocket per logged-in tab for queue + match events; **polling stays as a fallback** — every screen must work with polling alone, so a dropped socket degrades instead of breaking.

## WebSocket

`GET /api/ws` (upgraded). First client message must be `{"type":"auth","token":"…"}` within 5s, or the server closes with code 4401.

Server → client events:

| Event | Payload | When |
| --- | --- | --- |
| `queue_status` | `{waited_s, window}` | every 5s while queued |
| `match_found` | `{match_id, opponent: {username, rating, kind}}` | matchmaker created a match |
| `opponent_submitted` | `{match_id}` | other human submitted (no prompt content!) |
| `judging_progress` | `{match_id, done, total, queue_position}` | each case finishes |
| `match_complete` | `{match_id}` | client then re-fetches via REST |

Client → server: `auth`, `ping`. **No game actions over the socket** — submits, drafts, queueing all stay REST so authorization lives in one place.

Events carry IDs and counts only; full state is always re-fetched over REST. That keeps the socket from becoming a second API that needs its own authorization.

## Implementation

- In-process connection registry `user_id → set[WebSocket]` (POC, single backend process — consistent with the single worker in `04`).
- Services publish events via `notify(user_id, event)`; if a user has no socket, the event is dropped (polling covers it).
- Heartbeat: server pings every 20s; client reconnects with exponential backoff (1s → 30s).
- nginx config needs `Upgrade`/`Connection` headers for `/api/ws`.

Scaling beyond one process would need Postgres `LISTEN/NOTIFY` or Redis pub/sub — documented as future work, not built.

## Tests

- Unauthenticated socket closed with 4401 after timeout.
- `match_found` delivered to both players; `opponent_submitted` never contains prompt text.
- Frontend: losing the socket falls back to polling (Vitest with a mocked socket).
