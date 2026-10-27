# 02 — Database Schema

Parent: [00-high-level-plan.md](00-high-level-plan.md) · M2 subset in [01](01-m2-vertical-slice.md)

PostgreSQL 16, SQLAlchemy 2 models, Alembic migrations. `pgvector` extension added in the migration that introduces task embeddings.

## Conventions

- `id BIGINT IDENTITY` PKs; `created_at TIMESTAMPTZ DEFAULT now()` everywhere.
- Enums stored as `TEXT` + `CHECK` constraint (easier to migrate than Postgres enums).
- Foreign keys always indexed. `ON DELETE CASCADE` only for pure child rows (cases, results).
- Every migration is reversible (`downgrade` implemented) and tested in CI against a real Postgres.

## Tables

### Identity & rating

```text
users
  id, username TEXT UNIQUE (3–32, [A-Za-z0-9_]), password_hash TEXT,
  rating INT DEFAULT 1200, games_played INT DEFAULT 0,
  is_bot BOOL DEFAULT false, bot_level TEXT NULL,          -- bots are users (08)
  created_at
  INDEX (rating) WHERE NOT is_bot                          -- leaderboard

rating_history
  id, user_id → users, match_id → matches,
  old_rating INT, new_rating INT, k_factor INT, created_at
  UNIQUE (user_id, match_id)                               -- rating applied at most once (09)
```

### Tasks

```text
tasks
  id, title, category CHECK IN ('extraction','classification','transformation','reasoning','code','creative'),
  instructions TEXT, difficulty INT 1–5,
  mode CHECK IN ('ranked','creative'),
  status CHECK IN ('pending','valid','rejected','retired'),
  reject_reason TEXT NULL,
  source CHECK IN ('handwritten','generated'),
  generation_run_id → generation_runs NULL,
  reference_solution TEXT NULL,                            -- generated Python (06); never sent to clients
  embedding VECTOR(…) NULL,                                -- dim set once qwen3-embedding output size is known
  created_at
  INDEX (status, mode, difficulty)

task_cases
  id, task_id → tasks CASCADE, position INT,
  input TEXT, expected TEXT,
  checker CHECK IN ('exact','normalized','json_equal','numeric','regex','unit_tests'),
  checker_args JSONB NULL,                                 -- e.g. numeric tolerance
  is_hidden BOOL,
  status CHECK IN ('active','dropped'), drop_reason TEXT NULL   -- cross-check disagreement (06)
  UNIQUE (task_id, position)

generation_runs
  id, model TEXT, prompt_version TEXT, started_at, finished_at,
  outcome CHECK IN ('accepted','rejected','error'), details JSONB
```

### Matchmaking & matches

```text
queue_entries
  id, user_id → users UNIQUE,                              -- one queue slot per user
  rating_at_join INT, joined_at
  INDEX (rating_at_join), INDEX (joined_at)

matches
  id, task_id → tasks,
  mode CHECK IN ('practice','ranked','creative'),
  opponent_kind CHECK IN ('none','human','ghost','bot'),
  status CHECK IN ('writing','judging','complete','judge_failed','forfeit','void'),
  executor_model TEXT, executor_settings JSONB,            -- frozen at match start
  started_at, deadline TIMESTAMPTZ, completed_at NULL,
  winner_user_id → users NULL, is_draw BOOL DEFAULT false
  INDEX (status), INDEX (task_id)

match_players
  match_id → matches CASCADE, user_id → users,
  slot SMALLINT CHECK IN (1,2),
  is_ghost BOOL DEFAULT false,
  ghost_source_match_id → matches NULL,                    -- where the ghost prompt came from
  prompt_text TEXT NULL, prompt_chars INT NULL,
  submitted_at NULL, final_score REAL NULL, elo_delta INT NULL
  PRIMARY KEY (match_id, slot), UNIQUE (match_id, user_id)
  INDEX (user_id)                                          -- match history

case_results
  id, match_id → matches CASCADE, slot SMALLINT, case_id → task_cases,
  executor_output TEXT NULL, score REAL, error TEXT NULL,
  latency_ms INT, input_tokens INT, output_tokens INT
  UNIQUE (match_id, slot, case_id)                         -- idempotent judging retries
```

### AI observability, judge, security

```text
llm_calls
  id, role CHECK IN ('executor','generator','solver','judge','bot','embed'),
  model TEXT, match_id NULL, generation_run_id NULL,
  latency_ms, input_tokens, output_tokens, error TEXT NULL, created_at
  INDEX (role, created_at)

judge_calls                                                -- creative mode (12)
  id, match_id → matches, case_id → task_cases, order CHECK IN ('AB','BA'),
  raw_output TEXT, parsed_ok BOOL, verdict CHECK IN ('A','B','tie') NULL, rationale TEXT NULL

injection_flags
  id, match_id → matches, user_id → users, detector TEXT, details JSONB,
  reviewed BOOL DEFAULT false, created_at

eval_labels                                                -- human labels for evaluation (14)
  id, labeler TEXT, task_id, prompt_a TEXT, prompt_b TEXT, winner CHECK IN ('A','B','tie'), created_at
```

## Relationships

```text
users 1─* match_players *─1 matches *─1 tasks 1─* task_cases
users 1─* rating_history *─1 matches
matches 1─* case_results *─1 task_cases
tasks *─1 generation_runs
matches 1─* judge_calls, injection_flags, llm_calls
```

## Migration order

| # | Migration | Milestone |
| --- | --- | --- |
| 0001 | users, tasks, task_cases, matches, match_players, case_results (M2 subset) | M2 |
| 0002 | queue_entries, rating_history, opponent/ghost columns, bot columns | Nov 2 week |
| 0003 | generation_runs, task provenance columns, case status, llm_calls | Nov 9 week |
| 0004 | pgvector + tasks.embedding | Nov 9 week |
| 0005 | judge_calls, injection_flags, eval_labels | before M3 |

## Integrity rules enforced in the DB (not just the app)

- One queue slot per user (`UNIQUE user_id`).
- A rating change applies once per user per match (`UNIQUE (user_id, match_id)` on `rating_history`).
- A case is scored once per player per match (`UNIQUE` on `case_results`) → retrying judging is safe.
- Hidden cases and `reference_solution` are only read by server-side code. API serializers whitelist fields; a test asserts they never appear in task responses.

## Tests

- Migrations: `upgrade head` → `downgrade base` → `upgrade head` on a fresh Postgres in CI.
- Constraint tests: duplicate queue entry, double rating application, duplicate case result → `IntegrityError`.
- Seed is idempotent (run twice → same row counts).
