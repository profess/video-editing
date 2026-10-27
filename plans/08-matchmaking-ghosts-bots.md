# 08 — Matchmaking, Ghosts & Bots

Parent: [00](00-high-level-plan.md) decision D5 · Creates matches for: [07](07-match-lifecycle.md) · Ratings: [09](09-elo.md)

## Flow

```text
POST /api/queue  →  queue_entries row
        │
  matchmaker loop (every 1s)
        │
  t < 15s:  look for a human within the rating window
  t ≥ 15s:  look for a ghost
  ghost not found: bot
        │
  create match (07), delete queue entries, notify client(s)
```

## Human pairing

- Window widens with wait time: `±100` at 0s, `+50` every 5s, max `±400`.
- Pairing runs in one transaction with `SELECT … FOR UPDATE SKIP LOCKED` on `queue_entries`, so two matchmaker ticks (or two workers) can't pair the same player twice.
- Pick the closest-rated candidate; ties → longest waiting.
- Don't pair the same two players twice in a row (avoids win-trading loops).

## Task selection

For a new match, choose a `valid` ranked task that:
1. neither player has seen before (join on `match_players`),
2. has difficulty matched to the average rating (bands: <1100 → 1–2, 1100–1400 → 2–3, >1400 → 3–5),
3. at random among the rest.

If the pool is exhausted for a player, allow repeats of tasks seen > 14 days ago and log it (signal the generator needs to catch up).

## Ghosts

A ghost is a **past human submission** on a chosen task, replayed as the opponent.

- Candidate ghosts: `match_players` rows on the chosen task where the match was `COMPLETE`, the player is not you, and the player's rating at the time was within ±200 of yours.
- Pick the one closest in rating. Store `ghost_source_match_id`.
- The ghost's prompt is **re-run** on the current executor (`05`).
- UI shows the ghost's username with a "ghost" badge — never pretend it's live.

## Bots

Bots are `users` rows with `is_bot=true` and a fixed `bot_level` + fixed rating:

| Bot | Rating | How it writes its prompt |
| --- | --- | --- |
| `bot_bronze` | 1000 | Instructions pasted verbatim (the lazy baseline from `06`) |
| `bot_silver` | 1200 | `gpt-oss` asked to write a prompt, given the instructions + sample only, 1 attempt |
| `bot_gold` | 1400 | `gpt-oss` writes a prompt, tests it on the **sample case only**, revises once |

- Bot prompts are generated at match creation and cached per (task, bot) — the same bot on the same task always uses the same prompt.
- Bots never see hidden cases (same information as a human).
- **Calibration**: bot ratings are fixed initially; after ~50 games against humans, set each bot's rating to its observed Elo (report this in `14` — it's a check on whether the ladder means anything).

Every bot game also creates a stored submission, which seeds future ghosts (cold-start solution).

## Rating effects (resolves open question from 00)

| Opponent | Human's K | Opponent's rating changes? |
| --- | --- | --- |
| Human | full | yes |
| Ghost | ½ K | no (owner isn't present) |
| Bot | ½ K | no (fixed) |

Rationale: ghost/bot games are less informative and farmable; half K keeps them meaningful but limits farming. **Your decision to confirm.**

## Endpoints & client notifications

| Method | Path | Notes |
| --- | --- | --- |
| POST | `/api/queue` | 409 if already queued or in an active match |
| DELETE | `/api/queue` | Leave queue |
| GET | `/api/queue` | `{queued, waited_s, window}` |

Client learns about the match via WebSocket `match_found` (`10`), or polling `GET /api/queue` → `{match_id}` as fallback.

## Tests

- Two queued players within window → one match; outside window → paired after widening.
- Concurrent matchmaker ticks don't double-pair (run two in parallel against real Postgres).
- No human after 15s → ghost; no ghost → bot.
- Task selection excludes tasks either player has seen.
- Ghost/bot match updates only the human's rating with ½ K.
