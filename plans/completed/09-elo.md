# 09 — Elo Rating

Parent: [00](00-high-level-plan.md) · Called by: [07](07-match-lifecycle.md) on `COMPLETE` / `FORFEIT`

> **Status 2026-10-27: implemented** (`app/ratings.py`, `app/routers/players.py`, migration `0006`).
> - **Ratings:** Elo exactly as below, applied right after judging, plus a catch-up pass in the background loop for forfeits and any match whose post-judging step didn't run.
> - **Exactly once:** a conditional `matches.rated_at` stamp, `UNIQUE(user_id, match_id)` on `rating_history`, and users locked `FOR UPDATE` in id order.
> - **Endpoints:** `GET /api/leaderboard` (cursor paging, bots as reference lines), `GET /api/users/{username}`, `GET /api/me/matches`.
> - **UI:** leaderboard, profile with a rating chart, history, and the Elo change on results.
> - **Verified:**
>   - 18 tests, including the known values (+K/2 for equal ratings; about +0.91·K for a 400-point underdog).
>   - A two-thread test on MariaDB: two matches sharing a player lose no update.
>   - A live run: beating bot_silver at half K gave exactly +10 (1200 → 1210), and the bot didn't move.
> - **Deviations:**
>   - The concurrency test found that MariaDB's default snapshot isolation turns a contended `FOR UPDATE` into error 1020. The engine now runs at READ COMMITTED (`02` status).
>   - The rating update is a separate transaction from judging, so a failure can't undo a result. The catch-up pass retries it.
>   - Profiles show other players' ratings and records but not their match lists. Only your own history is listed.
> - **Not yet:** the WebSocket `match_complete` push (`10`).

## Formula

Standard Elo:

```text
E_a = 1 / (1 + 10^((R_b − R_a) / 400))
R_a' = R_a + K · (S_a − E_a)
```

- Start rating: 1200.
- `S ∈ {1, 0.5, 0}` — win / draw / loss as decided by `05` (accuracy, then shorter-prompt tiebreak).
- `K = 40` for the first 10 games, `K = 20` after. Ghost/bot matches use `K/2` (`08`).
- Ratings rounded to integers at write time; store the exact delta applied.

`OPEN` resolved as **binary outcome, not margin-aware**, for the POC: simpler to explain and test. Margin-aware (S = score share) is a documented alternative to evaluate later.

`OPEN` resolved as **Elo, not Glicko-2**: Glicko-2's uncertainty is nicer for a small player base, but harder to explain and test in the time available. Revisit only if ratings swing wildly in testing.

## Outcomes that change rating

| Match end | Rating change |
| --- | --- |
| COMPLETE | yes |
| FORFEIT | yes — non-submitter loses, submitter wins |
| VOID, JUDGE_FAILED | no |
| Practice / creative | no |

## Applying ratings atomically

In one DB transaction:

```text
SELECT users … FOR UPDATE (both players, ordered by id to avoid deadlocks)
compute new ratings from the locked values
INSERT rating_history (UNIQUE user_id, match_id)  ← duplicate → rollback, already applied
UPDATE users SET rating, games_played
UPDATE match_players SET elo_delta
```

The `UNIQUE` constraint makes rating application idempotent even if judging is retried.

## Leaderboard

- `GET /api/leaderboard?cursor=` → top players by rating, excluding bots and players with < 5 games. Bots are returned separately as reference lines (`{bots: [{username, rating}]}`) so the UI can show "you're above bot_silver".
- `GET /api/users/{username}` → rating, games, W/D/L, rating history series for a chart.
- After `COMPLETE`/`FORFEIT`, the rating service's result is pushed as WS `match_complete {result, elo_delta, new_rating}` (`10`).

Status for M3: confirmed as-is by D11 (`00`, `16` §7). Blocked by `05` two-player winner and `08` queue + bots (dependency graph in `00`).

## Tests

- Known-value tests: equal ratings win → +K/2; 400-point underdog win → ≈ +0.91·K.
- Draw between equals → no change.
- K switches after game 10; half K for ghost/bot.
- Applying the same match twice → second call no-ops.
- Concurrent rating updates for two matches sharing a player → no lost update.
- Ratings are zero-sum in human vs human matches.
