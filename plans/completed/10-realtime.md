# 10 — Real-time Updates (WebSocket)

Parent: [00](00-high-level-plan.md) decision D9 · Build plan: [16](16-m3-live-battle.md) · Used by: [07](07-match-lifecycle.md), [08](08-matchmaking-ghosts-bots.md), [11](11-frontend.md) · Security: [13](13-security-prompt-injection.md) T5, T12

> **Status 2026-10-27: implemented** (`app/realtime.py`, `app/routers/ws.py`, `frontend/src/lib/ws.ts`, `useMatchRoom`).
> - **Protocol:** auth as the first message (4401 otherwise), room joins, masked draft streaming (10/s token bucket, a 400-character cap, stale revisions ignored), and at most 5 sockets per user (4429).
> - **Events:** `match_snapshot`, `opponent_draft`, `opponent_submitted`, `status`, `case_progress`, `match_complete`, `match_found`. Bots' typing is pushed each tick.
> - **Delivery:** events are queued on the DB session and sent only after commit (a SQLAlchemy `after_commit` hook). Drafts are written to the DB every 3s and on disconnect, so the deadline sweeper can auto-submit them.
> - **Verified:**
>   - 15 tests, including a frame-recording test showing no 8-character run of the opponent's prompt reaches the other player before the end, and a 500-sample mask property test.
>   - Live: a browser user against a WebSocket client. The other player saw only masked dots and received every event in order, and the plaintext appeared 0 times in their frames.
> - **Deviations:**
>   - `queue_status` isn't pushed. The client polls `GET /api/queue` every second, because the poll doubles as the queue heartbeat (`08`).
>   - The bot draft ticker runs every 1s in the shared loop, not every 250–500ms.
>   - There is no server-initiated ping. The client pings every 20s, and the server closes after 45s of silence.

## Decision (revised 2026-10-27)

- **M2** used polling only, through `GET /api/matches/{id}` every 1.5s.
- **M3** has one WebSocket per tab, and it is the **primary** channel for the queue, the live arena, and judging progress. It carries one game action: **draft streaming**.
  - Drafts change on every keystroke, so a REST call per change is too heavy.
  - Every other action stays on REST: queueing, submitting, and testing against the sample.
- **Polling stays as a fallback.** Every screen must still work with polling alone. With no socket, the opponent column shows "live view paused", and drafts autosave over `PUT /api/matches/{id}/draft` every 10s.

## Connection

`GET /api/ws` upgrades to a WebSocket. The first client message must be `{"type":"auth","token":"…"}` within 5s, or the server closes the connection with code 4401. The token goes in a message rather than the URL so it doesn't end up in nginx logs.

## Messages

### Client → server

| Message | Payload | Rules |
| --- | --- | --- |
| `auth` | `{token}` | The first message. |
| `ping` | `{}` | Every 20s. |
| `join_match` | `{match_id}` | Allowed only if you're a player in this match. The server replies with `match_snapshot`. |
| `draft` | `{match_id, text, rev}` | Only while `WRITING`, from a player who hasn't submitted. `text` is the full draft, capped at 2000 characters, and `rev` increases with each send. The client debounces to 300ms; the server rate-limits to 10 per second per connection. |

### Server → client

| Event | Payload | When |
| --- | --- | --- |
| `queue_status` | `{waited_s, window, bot_in_s}` | Every 2s while you're queued. |
| `match_found` | `{match_id, opponent: {username, rating, kind}}` | The matchmaker created your match. |
| `match_snapshot` | `{status, server_time, deadline, you: {draft, submitted}, opponent: {view, submitted}}` | On `join_match` and after a reconnect. |
| `opponent_draft` | `{match_id, view: {masked, chars, lines}, typing: bool}` | The opponent's draft changed, at most every 250ms. |
| `opponent_submitted` | `{match_id}` | The opponent submitted. |
| `status` | `{match_id, status, server_time}` | Any state change: `JUDGING`, `FORFEIT`, `VOID`. |
| `case_progress` | `{match_id, side: you\|opponent, position, passed, done, total}` | Each case finishes judging. Pass/fail only; outputs come via REST at the end. |
| `match_complete` | `{match_id, result, elo_delta, new_rating}` | Judging and Elo are done. The client then fetches the full results over REST, which is where the opponent's plaintext prompt first appears. |
| `error` | `{code, message}` | A rejected message, for example `not_writing`, `rate_limited`, or `too_long`. |

### Invariants

- **The opponent's plaintext prompt never travels over the socket.**
  - `view.masked` is built on the server by `mask(text)`, which replaces every non-whitespace character with `•` and keeps spaces and line breaks.
  - The plaintext is exposed only through `GET /api/matches/{id}` once the match is `COMPLETE`, `FORFEIT`, or `VOID`.
- `server_time` is sent with every snapshot and status event, and the client runs its countdown from `deadline − server_time`. This matters because clock drift between machines would otherwise show the two players different times.
- REST stays the source of truth. If an event is missed, the next `match_snapshot` or REST fetch brings the client back in sync.

## Implementation

- **Connection registry:** an in-process `Hub` mapping `user_id` to a set of sockets, plus `match_id` to a set of `user_id`s for joined rooms. This works because of the single backend process, consistent with the single worker in `04`.
- **`hub.notify(user_id, event)` and `hub.broadcast_match(match_id, event, exclude=user_id)`.** If a user has no socket the event is dropped, and polling covers it.
- **Draft handling (`draft`):**
  1. Validate the match, membership, `WRITING` status, the user not having submitted, the length cap, and `rev` being newer than the last one.
  2. Keep the latest draft in memory.
  3. Write it to `match_players.prompt_text` at most every 3s, plus on submit and at the deadline, so auto-submit always has it.
  4. Broadcast `opponent_draft` to the other player.
- **Match ticker:** a background loop running every 250–500ms.
  - Advances bot drafts. A bot's draft is a function of time, as in `16` §6.
  - Sends `opponent_draft` for each bot.
  - Fires bot submits.
  - Runs the deadline sweep from `07`.
  - The matchmaker from `08` runs on its own 1s loop.
- **Judging:** `judging.py` takes an optional `on_case(side, position, passed)` callback, which the hub turns into `case_progress`.
- **Heartbeat and reconnect:** the server closes a connection after 45s without a ping. The client reconnects with exponential backoff from 1s up to 30s, re-sends `auth` and `join_match`, and gets a fresh snapshot.
- **nginx:** add `proxy_set_header Upgrade $http_upgrade; Connection "upgrade"` and `proxy_read_timeout 75s` for `/api/ws`. The CSP `connect-src 'self'` already covers `ws:` and `wss:` on the same origin in current browsers; if a test shows otherwise, add `ws:` and `wss:` explicitly.

Running more than one process would need Redis pub/sub (MariaDB has no `LISTEN/NOTIFY` equivalent, D12). That's documented as future work and not built.

## Tests

- **Auth:** an unauthenticated socket is closed with 4401 after the timeout, and `join_match` for a match you aren't in returns an `error` without joining the room.
- **Matchmaking delivery:** `match_found` reaches both players in a human-vs-human match.
- **Drafts:**
  - A draft from A produces an `opponent_draft` for B whose `masked` contains no non-whitespace character other than `•`.
  - A **property test** over random prompts asserts this.
  - A draft after submitting or after the deadline returns `error not_writing`.
  - A draft over the rate limit returns `rate_limited`.
  - A stale `rev` is ignored.
- **No plaintext leak:** record every frame B receives during a full match. None of them contains A's prompt or any 8-character substring of it before `match_complete`.
- **Bots:** the bot's draft grows monotonically and is complete at `finish_at`, and the bot submits exactly once. Use a fake clock.
- **Reconnect:** a reconnect mid-match returns a snapshot with the correct `deadline` and both submit states.
- **Frontend:** losing the socket falls back to polling, using Vitest with a mocked socket, and the countdown is driven by server time.
