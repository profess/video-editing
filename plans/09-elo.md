# 09 — Elo Rating

Parent: [00](00-high-level-plan.md) · Called by: [07](07-match-lifecycle.md) on `COMPLETE` / `FORFEIT`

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
- After `COMPLETE`/`FORFEIT`, the rating service's result is pushed as WS `match_complete {result, elo_delta, new_rating}` (`10`).

Status for M3: confirmed as-is by D11 (`00`, `16` §7).
- `GET /api/users/{username}` → rating, games, W/D/L, rating history series for a chart.

## Tests

- Known-value tests: equal ratings win → +K/2; 400-point underdog win → ≈ +0.91·K.
- Draw between equals → no change.
- K switches after game 10; half K for ghost/bot.
- Applying the same match twice → second call no-ops.
- Concurrent rating updates for two matches sharing a player → no lost update.
- Ratings are zero-sum in human vs human matches.
