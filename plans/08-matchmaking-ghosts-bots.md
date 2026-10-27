# 08 — Matchmaking, Ghosts & Bots

Parent: [00](00-high-level-plan.md) decision D5 · Creates matches for: [07](07-match-lifecycle.md) · Ratings: [09](09-elo.md)

> **Status 2026-10-27: queue and bots implemented** (`app/matchmaking.py`, `app/jobs.py`, `/api/queue`, migrations `0004`–`0005`).
> - **Pairing:** humans are paired within a rating window that starts at ±100, widens by 50 every 5s, and caps at ±400. Queue rows are locked with `FOR UPDATE SKIP LOCKED`. Back-to-back rematches are not allowed.
> - **Bot fallback:** after `BOT_WAIT_S` (default 8s), you get the closest-rated bot (bronze 1000, silver 1200, gold 1400). Bots play the prompts measured in `17` and submit at a random point between 35% and 80% of the timer.
> - **Task choice:** unseen tasks first, then the right difficulty band, then the least recently seen.
> - **Housekeeping:** stale queue entries are dropped after 120s without a poll. Ranked results hide expected outputs (`07`).
> - **Verified:**
>   - 13 tests, including a two-thread test on MariaDB showing concurrent ticks never double-pair.
>   - A live run against a bot: matched in 4.2s with bot_silver, gold prompt 1.00 vs the bot's 0.67, win on accuracy.
>   - A live human-vs-human run: two queued players were paired with each other, not with bots.
> - **Deviations:**
>   - There is no `opponent_kind` column; it is derived from `users.is_bot`.
>   - The matchmaker runs inside the single 1s background loop, not a separate one.
>   - `match_found` is learned by polling `GET /api/queue`, which also acts as the queue heartbeat. The WebSocket push comes with `10`.
>   - The difficulty bands are a preference, not a filter. Every playable task is difficulty 3–4, so a strict 1–2 band for ratings under 1100 would leave nothing.
> - **Not yet:** ghosts (deferred by D11); bot calibration, which needs about 50 human games (`14`).

## Flow

> **Revised 2026-10-27 for M3 (`16`):** ghosts are deferred. The queue is **human first, then a bot** after `BOT_WAIT_S` (default 8s; set it to 0 for demos). Bot prompts are hand-written per task for now.

```text
POST /api/queue  →  queue_entries row
        │
  matchmaker loop (every 1s)
        │
  t < BOT_WAIT_S:  look for a human within the rating window
  t ≥ BOT_WAIT_S:  bot with rating closest to yours        (ghost step slots in here later)
        │
  create match (07), delete queue entries, WS match_found to the human(s) (10)
```

## Human pairing

- Window widens with wait time: `±100` at 0s, `+50` every 5s, max `±400`.
- Pairing runs in one transaction with `SELECT … FOR UPDATE SKIP LOCKED` on `queue_entries` (supported by MariaDB ≥ 10.6; InnoDB row locks), so two matchmaker ticks (or two workers) can't pair the same player twice.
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

- **Built (`17`):** the bronze/silver/gold prompts for each ranked task are written and measured, and live in `app/task_bank/<task>.py` until the table below exists. Bronze is a one-line prompt, not the pasted instructions (D13).
- Bot prompts live in `bot_prompts(task_id, bot_user_id UNIQUE together, prompt_text, source handwritten|generated)`; the same bot on the same task always uses the same prompt. **M3: all handwritten** with the step-1 task bank (`16`); the `gpt-oss` methods in the table above replace them later. A ranked task without all three bot prompts isn't eligible for bot matches.
- **Typing simulation** (so the arena's right column is live, `16` §6): `finish_at = started_at + U(0.35, 0.80) × writing_time`, stored on the bot's `match_players` row; visible draft = prefix proportional to elapsed time, computed by the match ticker (`10`), so it is restart-safe. The bot submits at `finish_at`.
- Bots never see hidden cases (same information as a human).
- **Calibration**: bot ratings are fixed initially; after ~50 games against humans, set each bot's rating to its observed Elo (report this in `14` — it's a check on whether the ladder means anything).

Every bot game also creates a stored submission, which seeds future ghosts (cold-start solution).

## Rating effects (resolves open question from 00)

| Opponent | Human's K | Opponent's rating changes? |
| --- | --- | --- |
| Human | full | yes |
| Ghost | ½ K | no (owner isn't present) |
| Bot | ½ K | no (fixed) |

Rationale: ghost/bot games are less informative and farmable; half K keeps them meaningful but limits farming. **Adopted for M3 (D11)**, revisit after bot calibration.

## Endpoints & client notifications

| Method | Path | Notes |
| --- | --- | --- |
| POST | `/api/queue` | 409 if already queued or in an active match |
| DELETE | `/api/queue` | Leave queue |
| GET | `/api/queue` | `{queued, waited_s, window, bot_in_s}`, or `{match_id}` once matched |

Client learns about the match via WebSocket `match_found` (`10`), or polling `GET /api/queue` → `{match_id}` as fallback. Queue entries older than 2 min without a socket or poll are dropped (closed tab).

## Tests

- Two queued players within window → one match; outside window → paired after widening.
- Concurrent matchmaker ticks don't double-pair (run two in parallel against real MariaDB).
- No human after `BOT_WAIT_S` → closest-rated bot; a second human joining before then → paired with the first, not a bot.
- Bot typing: draft prefix grows monotonically and bot submits exactly once at `finish_at` (fake clock).
- Task selection excludes tasks either player has seen.
- Ghost/bot match updates only the human's rating with ½ K.
