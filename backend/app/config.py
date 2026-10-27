from pydantic_settings import BaseSettings, SettingsConfigDict

DEFAULT_JWT_SECRET = "dev-only-change-me"


class Settings(BaseSettings):
    model_config = SettingsConfigDict(env_file=".env", extra="ignore")

    env: str = "development"
    database_url: str = "postgresql+psycopg://arena:arena@localhost:5432/arena"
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
    # v1 = all prompt-injection mitigations; v0 = naive judge, kept only for the before/after demo (plans/13).
    judge_version: str = "v1"

    max_prompt_chars: int = 2000
    submits_per_hour: int = 30
    login_max_failures: int = 10
    login_window_s: int = 15 * 60
    # Comma-separated, e.g. ADMIN_USERNAMES=mark,arthakar
    admin_usernames: str = ""

    def is_admin(self, username: str) -> bool:
        return username in {u.strip() for u in self.admin_usernames.split(",") if u.strip()}


settings = Settings()
