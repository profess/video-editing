# 03 — Authentication & Authorization

> **Status 2026-10-27:** accounts, JWT, and the authorization rules are implemented. After a match ends, either player sees both prompts (`opponent_prompt` on `GET /api/matches/{id}`). Before then, only *whether* the opponent has submitted is visible, never what they wrote. Logins are case-insensitive. Not done: password reset and public replays (both `OPEN`).

Parent: [00-high-level-plan.md](00-high-level-plan.md) · Related: [13-security](13-security-prompt-injection.md)

## Scope

Username + password accounts. No email, OAuth, or password reset for the proof of concept (`OPEN`: add password reset only if time allows).

## Mechanics

| Piece | Choice | Notes |
| --- | --- | --- |
| Password hashing | PBKDF2-SHA256, 310k iterations, 16-byte random salt (stdlib `hashlib`) | No native deps; constant-time compare via `hmac.compare_digest` |
| Session | JWT (HS256) in `Authorization: Bearer`, 24h expiry | Secret from `JWT_SECRET` env; app refuses to start with the default secret when `ENV=production` |
| Token storage (frontend) | `localStorage` | XSS is the main risk → React escaping, no `dangerouslySetInnerHTML`, strict CSP from nginx. Because we use bearer headers, not cookies, CSRF does not apply |
| WebSocket auth (10) | Token sent in the first message after connect, not in the URL (URLs end up in logs) | |
| Login throttling | 10 failed attempts / 15 min per username + per IP → 429 | In-memory for POC |

## Endpoints

| Method | Path | Notes |
| --- | --- | --- |
| POST | `/api/auth/register` | 201 + token; 409 username taken; 422 validation |
| POST | `/api/auth/login` | 200 + token; 401 generic "invalid username or password" (no user enumeration) |
| GET | `/api/auth/me` | Current user + rating |

## Authorization rules

All endpoints except register/login require a valid token. Resource rules:

| Resource | Rule |
| --- | --- |
| Match (read) | Only players in the match, **until** it's complete; after completion, either player can see both prompts (replay). `OPEN`: public replays? |
| Match (submit) | Only your own slot, only while `status = writing` and before `deadline` |
| Opponent prompt | Never visible before both submitted / match complete |
| Hidden cases, reference solutions | Never returned by any endpoint |
| Queue | You can only enqueue/dequeue yourself |
| Admin (task review, injection flags) | `users.is_admin` flag, set manually in DB |
| Bots | `is_bot` users can't log in (no password hash) |

The LLM never has access to any data beyond what the backend hands it for one call, so "agent reaches data the user can't see" (§6.9) is ruled out structurally: no LLM call gets DB tools scoped beyond the task being generated (see `06`).

Unauthorized access to an existing resource returns **404**, not 403, so match IDs can't be probed.

## Tests

- Register/login happy path; duplicate username; wrong password; malformed token; expired token.
- Every protected route returns 401 without a token (parametrized over the route table).
- User B cannot read/submit to user A's match (404).
- Opponent prompt hidden while match is `writing`.
- Default `JWT_SECRET` + production env → startup fails.
