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

    max_prompt_chars: int = 2000


settings = Settings()
