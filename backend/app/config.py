"""Configuration from environment variables (and `.env`), plan §10."""

from functools import lru_cache
from pathlib import Path

from pydantic_settings import BaseSettings, SettingsConfigDict


class Settings(BaseSettings):
    model_config = SettingsConfigDict(env_file=("../.env", ".env"), extra="ignore")

    database_url: str = "mysql+asyncmy://editor:editor@localhost:3306/editor"
    data_dir: Path = Path("./data")

    nrp_base_url: str = "https://ellm.nrp-nautilus.io/v1"
    nrp_api_key: str = ""
    llm_agent_model: str = "qwen3-small"
    llm_request_timeout_s: float = 90.0

    agent_max_llm_calls: int = 10
    agent_timeout_s: float = 180.0
    agent_concurrency: int = 2
    export_concurrency: int = 1

    max_upload_bytes: int = 2 * 1024**3
    font_file: Path = Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")
    ffmpeg_bin: str = "ffmpeg"
    ffprobe_bin: str = "ffprobe"

    log_level: str = "INFO"


@lru_cache
def get_settings() -> Settings:
    return Settings()
