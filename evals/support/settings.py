"""Settings from environment variables and the repo's `.env`."""

from functools import lru_cache
from pathlib import Path

from pydantic_settings import BaseSettings, SettingsConfigDict

REPO = Path(__file__).resolve().parents[2]


class Settings(BaseSettings):
    model_config = SettingsConfigDict(env_file=REPO / ".env", extra="ignore")

    nrp_base_url: str = "https://ellm.nrp-nautilus.io/v1"
    nrp_api_key: str = ""
    llm_agent_model: str = "qwen3-small"
    llm_vision_model: str = "gemma4-12b"
    llm_agent_vision: bool = False
    """True only if llm_agent_model accepts images; enables view_frames (plan 06)."""
    agent_max_view_calls: int = 6

    data_dir: Path = REPO / "data"

    @property
    def eval_dir(self) -> Path:
        """The fixtures, their cached indexes and the saved runs. Not in git."""
        return self.data_dir / "eval"


RESULTS_DIR = REPO / "plans" / "results"


@lru_cache
def get_settings() -> Settings:
    return Settings()
