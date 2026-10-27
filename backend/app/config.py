from pydantic_settings import BaseSettings, SettingsConfigDict

DEFAULT_JWT_SECRET = "dev-only-change-me"


class Settings(BaseSettings):
    model_config = SettingsConfigDict(env_file=".env", extra="ignore")

    env: str = "development"
    database_url: str = "mysql+pymysql://arena:arena@localhost:3306/arena?charset=utf8mb4"
    jwt_secret: str = DEFAULT_JWT_SECRET
    jwt_ttl_minutes: int = 60 * 24
    cors_origins: list[str] = ["http://localhost:5173"]

    nrp_base_url: str = "https://ellm.nrp-nautilus.io/v1"
    nrp_api_key: str = ""
    llm_fake: bool = False
    # Small fixed model with reasoning off so prompt quality matters (plans/04).
    llm_executor_model: str = "qwen3-small"
    llm_executor_concurrency: int = 6
    llm_executor_max_tokens: int = 512
    llm_executor_seed: int = 1234
    llm_timeout_s: float = 45.0
    # Creative-mode judge (plans/12): pinnable model, JSON mode, low reasoning effort.
    llm_judge_model: str = "gpt-oss"
    llm_judge_concurrency: int = 12
    llm_judge_reasoning_effort: str = "low"
    # Injection classifier shares the executor's model (and therefore its concurrency budget).
    llm_classifier_model: str = "qwen3-small"
    # Task generation (plans/06): a different family from the executor (D4, D8); embeddings for de-duplication.
    # gpt-oss, not qwen3: on 2026-10-27 qwen3 took 10s for a trivial tool call and stalled past 200s on the agent's
    # first turn, while gpt-oss answered in 0.9s. It is also a different family from the qwen3-small executor (D4).
    llm_generator_model: str = "gpt-oss"
    llm_embed_model: str = "qwen3-embedding"
    llm_embed_dims: int = 4096
    # The generator model answers long tool-calling conversations slowly (29s for one word on 2026-10-27), so
    # the executor's 45s timeout is far too short for it.
    llm_generator_timeout_s: float = 240.0
    # Task generation (plans/06).
    sandbox_url: str = "http://localhost:8001"
    generation_max_tool_calls: int = 12
    generation_duplicate_similarity: float = 0.90
    # v1 = all prompt-injection mitigations; v0 = naive judge, kept only for the before/after demo (plans/13).
    judge_version: str = "v1"

    max_prompt_chars: int = 2000
    # Match lifecycle (plans/07).
    writing_time_s: int = 300
    deadline_grace_s: int = 3
    sweep_interval_s: float = 1.0
    judging_recover_after_s: int = 120
    # Ranked queue (plans/08).
    bot_wait_s: float = 8.0
    queue_window_start: int = 100
    queue_window_step: int = 50
    queue_window_max: int = 400
    queue_stale_s: int = 120
    # A bot submits at a random point between these fractions of the writing time (plans/16 §6).
    bot_finish_min: float = 0.35
    bot_finish_max: float = 0.80
    # Elo (plans/09).
    elo_k_new: int = 40
    elo_k: int = 20
    elo_new_games: int = 10
    leaderboard_min_games: int = 5
    # WebSocket (plans/10).
    ws_auth_timeout_s: float = 5.0
    ws_idle_timeout_s: float = 45.0
    ws_drafts_per_s: float = 10.0
    ws_max_sockets_per_user: int = 5
    ws_draft_persist_s: float = 3.0
    # Off in tests, which drive the sweeper directly instead of through a timer.
    background_jobs: bool = True
    submits_per_hour: int = 30
    login_max_failures: int = 10
    login_window_s: int = 15 * 60
    # Comma-separated, e.g. ADMIN_USERNAMES=mark,arthakar
    admin_usernames: str = ""

    def is_admin(self, username: str) -> bool:
        return username in {u.strip() for u in self.admin_usernames.split(",") if u.strip()}


settings = Settings()
