# 16 — M3 Live Battle: queue → bot/human match → live arena → Elo

Parent: [00](00-high-level-plan.md) decisions D9–D11 · Detail plans: [07 lifecycle](07-match-lifecycle.md), [08 matchmaking](08-matchmaking-ghosts-bots.md), [09 Elo](09-elo.md), [10 realtime](10-realtime.md), [11 frontend](11-frontend.md), [13 security](13-security-prompt-injection.md)

This is the build plan that turns the demo into an actual battle. `07`–`11` hold the detailed rules; this file covers scope, build order, and acceptance.

## 1. Gaps in the current demo (2026-10-27)

| # | Gap | Why it matters | Fixed by |
| --- | --- | --- | --- |
| G1 | **No opponent in ranked.** A ranked match is solo practice. | The "battle" doesn't exist. | §3 steps 3–5 |
| G2 | **No queue.** You pick a task from a list. | The core flow is missing. | `08`, step 3 |
| G3 | **No Elo, leaderboard, or profile.** `users.rating` sits at 1200 forever. | There's no ladder. | `09`, step 6 |
| G4 | **No timer or deadline.** You can take as long as you want, and there are no drafts. | There's no pressure, and nothing to auto-submit. | `07`, step 2 |
| G5 | **Polling only.** Nothing happens live. | The match doesn't feel like a match. | `10`, step 4 |
| G6 | **One ranked task**, and it doesn't discriminate: a decent prompt also scores 6/6. | Most matches end in an accuracy tie decided by prompt length, so Elo turns into a prompt-golf ladder. Every bot match would also use the same task. | Step 1, a hard prerequisite |
| G7 | **No ranked bots.** Only the creative `house_bot` exists. | Nobody is on the other end of the queue. | `08`, step 3 |
| G8 | **No way to test a prompt against the sample** before submitting (feature 4 in `00`). | Players submit blind. | Step 5 (nice to have) |
| G9 | **No match history** and no way to see the opponent's prompt afterwards (feature 7). | Players can't learn from losses. | Step 6 |
| G10 | **Not deployed.** The plans 12/13 work is uncommitted. | Graders can't use it. | `15` |

The rest of this plan does **not** fix G6 by itself. Step 1 has to land first, or the Elo numbers will be noise.

## 2. Scope

**In:**
- A ranked queue that pairs you with a human, or falls back to a bot after a short wait.
- Bots at three skill levels.
- A 5:00 timer with server-side deadlines and auto-submit.
- A three-column live arena streamed over WebSocket.
- Live judging progress.
- Elo with history.
- A leaderboard, a basic profile, and a results page that reveals both prompts.

**Out, still planned:**
- Ghosts (`08`).
- Generated tasks (`06`).
- Glicko-2 and margin-aware Elo.
- Multiple backend processes (would need Redis pub/sub).
- Spectators.
- Creative-mode human-vs-human matches.

## 3. Build order

Each step ends in a working app.

| Step | Deliverable | Plans |
| --- | --- | --- |
| 0 | ✅ *done 2026-10-27* **Switch to MariaDB** (D12): driver, `UTCDateTime`, portable defaults, squashed migration, compose + CI service; all existing tests green on MariaDB before anything else lands | `02` §Switching to MariaDB, `15` |
| 1 | ✅ *done 2026-10-27: 6/10 pass (`17`)* **Task bank (`17`):** 10 handwritten ranked tasks (≥ 6 must pass) that each pass the gate (strong prompt ≥ 0.8, lazy prompt ≤ 0.6), plus hand-written bronze/silver/gold bot prompts per task. Measured with the existing executor and recorded in `results/`. | `06` §Handwritten |
| 2 | ✅ *done 2026-10-27* **Lifecycle:** `kind` (practice\|ranked), `started_at`, `deadline`, drafts, deadline sweeper, auto-submit, forfeit/void. Practice is unchanged. | `07` |
| 3 | ✅ *done 2026-10-27* **Queue + bots:** `queue_entries`, a matchmaker loop, human pairing, and a bot fallback after `BOT_WAIT_S`. Bots "type" on a schedule and submit. | `08` |
| 4 | ✅ *done 2026-10-27* **WebSocket:** `/api/ws`, auth, a match room, draft streaming, a masked opponent view, a server clock, and judging events. Polling still works. | `10`, `13` |
| 5 | ✅ *done 2026-10-27* **Arena UI:** the three-column Play page, a queue screen, and the countdown. Optionally a "Test on sample" button (3 tries per match). | `11` |
| 6 | ✅ *done 2026-10-27* **Elo:** `rating_history`, atomic idempotent updates, half K against bots, the Elo delta on the results page, `/leaderboard`, `/u/:username`, and history. | `09` |
| 7 | ✅ *done 2026-10-27 (Playwright runs locally, not in CI; bot calibration needs human games)* **Hardening and eval:** a concurrency test against MariaDB, WS abuse limits, a Playwright run of queue → bot → result, and a bot-calibration report. | `13`, `14`, `15` |

Steps 2–3 can be built in parallel with step 4. Step 5 needs both.

## 4. The match flow end to end

```text
Home: [Play ranked] ──POST /api/queue──► queue_entries
   │  WS queue_status every 2s ("searching… 4s, ±100")
   ▼
matchmaker tick (1s):
   human in window? → pair
   else waited ≥ BOT_WAIT_S (default 8s) → bot with rating closest to yours
   ▼
create match (status WRITING, deadline = now + 5:00, task chosen per 08)
   ▼
WS match_found → client navigates to /play/:id → WS join_match → match_snapshot
   ▼
Arena (WRITING):
   you type → WS draft (debounced 300ms) → server stores, sends masked view to opponent
   opponent/bot types → WS opponent_draft (masked) → right column updates live
   either submits (REST) → WS opponent_submitted → right column locks
   both submitted, or deadline passes → JUDGING
   ▼
JUDGING: WS case_progress per finished case → both columns fill with ✓/✗ live
   ▼
COMPLETE: Elo applied in one transaction → WS match_complete {result, elo_delta}
   → results view: both prompts unmasked, per-case outputs, rating change
```

## 5. The three-column arena

```text
┌──────────────────────┬───────────────────────────┬──────────────────────┐
│ YOU · 1234           │  Extract invoice fields   │ bot_silver · 1200 🤖 │
│                      │  ⏱ 3:12                   │                      │
│ ┌──────────────────┐ │                           │ ┌──────────────────┐ │
│ │ your prompt      │ │  Instructions …           │ │ •••• •• ••••• •• │ │
│ │ (editable)       │ │                           │ │ ••••• ••••••     │ │
│ │                  │ │  Sample input             │ │ ▌                │ │
│ └──────────────────┘ │  Sample expected          │ └──────────────────┘ │
│ 412 / 2000 · saved   │                           │ 318 chars · typing…  │
│ [Test on sample] [Submit] │                      │ ○ not submitted      │
├──────────────────────┴───────────────────────────┴──────────────────────┤
│ JUDGING   you ✓✓✗✓··   case 4/6   ✓✓✓✗··  opponent                     │
└─────────────────────────────────────────────────────────────────────────┘
```

- **Left:** your editor (the existing `PromptEditor`), a character counter, save status, Submit, and Test.
- **Middle:** the task. This means title, instructions, and the sample case, plus the countdown. During judging it shows progress.
- **Right:** the opponent's box, read-only, with name, rating, and a human/bot badge. It updates live while they type. **The text is masked until the match is complete:**
  - every non-whitespace character becomes `•`;
  - line breaks and spaces are kept, so you can watch the shape and length of their prompt grow;
  - a live character count and a typing indicator are shown;
  - then a submitted state.

  After `COMPLETE`, the box swaps to the real prompt.
- On narrow screens the layout falls back to tabs: You / Task / Opponent.

**Why masked (D10):** a live plaintext view makes copying the dominant strategy. You'd paste the opponent's prompt, trim it, and win the shorter-prompt tiebreak. Against a bot it's worse, because the gold bot's prompt is a ready-made answer.

Masking happens **on the server**. The opponent's plaintext never reaches your browser before `COMPLETE`, so dev tools can't reveal it (`13` T5).

## 6. Bots on the other end

The full rules are in `08`; this is the POC subset:
- Three bot users: `bot_bronze` 1000, `bot_silver` 1200, `bot_gold` 1400. They have fixed ratings and `is_bot=true`.
- Each bot has one prompt per task, stored in `bot_prompts(task_id, bot_user_id, prompt_text)` and **hand-written in step 1**. Generating them with `gpt-oss` (`08` silver/gold) comes later.
- **Typing simulation.** At match creation a bot gets `finish_at = started_at + U(35%, 80%) × writing_time`.
  - On each tick, its visible draft is the first `⌈len × elapsed / duration⌉` characters, with small random pauses, sent masked.
  - At `finish_at` it submits.
  - The draft is computed from time alone, with no per-bot state, so a backend restart can't strand a bot.
- The bot badge is always shown, so a bot is never passed off as a human.
- When the queue falls back to a bot, it picks the bot with the closest rating, so new players at 1200 meet silver.

## 7. Elo

Plan `09` is unchanged. The decisions D11 confirms for the POC:
- Binary outcome (win, draw or loss).
- K = 40 for the first 10 games, then 20.
- Bot matches use half K and the bot's rating doesn't move.
- FORFEIT counts as a result.
- VOID and JUDGE_FAILED don't change ratings.
- The 5% shorter-prompt tiebreak stays.

Bots are excluded from the leaderboard but shown as reference lines ("you're above bot_silver").

## 8. Acceptance criteria

- [ ] Clicking **Play ranked** with no other humans puts you in a match against a bot within `BOT_WAIT_S + 2s`.
- [ ] Two browsers queued at the same time are paired with each other, not with bots.
- [ ] While writing, each side's typing appears masked in the other's right column within 1s, for both human and bot opponents.
- [ ] Before `COMPLETE`, no WebSocket frame or REST response contains the opponent's prompt plaintext. This is checked by a test that records every frame.
- [ ] The countdown uses server time. At the deadline the draft is auto-submitted, a player with no draft forfeits, and if neither player wrote anything the match is void.
- [ ] Judging progress streams per case. Results show both prompts and the Elo delta.
- [ ] Ratings update exactly once even if judging runs twice, which an idempotency test covers.
- [ ] Concurrent queue ticks never double-pair, tested against MariaDB.
- [ ] Killing the socket mid-match leaves the match playable through polling. The opponent column then shows "live view paused".
- [ ] On the step 1 task bank, the lazy prompt scores ≤ 0.6 and the strong prompt ≥ 0.8 on every ranked task.

## 9. Risks

| Risk | Mitigation |
| --- | --- |
| The task bank doesn't discriminate (G6) | Step 1 gates everything. If a task fails, it's cut. |
| Players memorize tasks: 6–8 tasks plus revealed bot prompts | Prefer unseen tasks and allow repeats. Report repeat rate; `06` generation is the real fix. |
| Judging latency: 12 executor calls with a concurrency cap of 8 | Stream per-case progress so the wait is visible. Queue position comes from `07`. |
| WebSocket and single-process limits | One uvicorn worker (already true); document Redis as future work. |
| Draft flooding over the socket | Per-connection rate limit, 2000-character cap, debounce on the client (`13` T12). |
