"""Configuration from environment variables (and `.env`), plan §10."""

from functools import lru_cache
from pathlib import Path
from typing import Literal

from pydantic_settings import BaseSettings, SettingsConfigDict


class Settings(BaseSettings):
    model_config = SettingsConfigDict(env_file=("../.env", ".env"), extra="ignore")

    database_url: str = "mysql+asyncmy://editor:editor@localhost:3306/editor"
    data_dir: Path = Path("./data")

    nrp_base_url: str = "https://ellm.nrp-nautilus.io/v1"
    nrp_api_key: str = ""
    llm_agent_model: str = "qwen3-small"
    llm_vision_model: str = "gemma4-12b"
    llm_agent_vision: bool = False
    """True only if llm_agent_model accepts images; enables view_frames (plan 06)."""
    llm_request_timeout_s: float = 90.0

    agent_max_llm_calls: int = 16
    agent_timeout_s: float = 300.0
    agent_max_view_calls: int = 6
    agent_concurrency: int = 2
    export_concurrency: int = 1
    export_renderer: Literal["ffmpeg", "compositor"] = "ffmpeg"
    """`compositor` exports through the renderer service (plans/07-a2); A5 makes it the default."""
    renderer_url: str = "http://renderer:8300"
    backend_internal_url: str = "http://backend:8000"
    """How the renderer reaches this backend (media downloads, output upload)."""
    render_poll_interval_s: float = 1.0
    render_busy_wait_s: float = 60.0
    render_max_duration_ms: int = 600_000
    """Compositor exports are capped at 10 minutes until streaming lands (DECISIONS 020)."""

    # Footage index (plan 03): analysis jobs, Whisper on CPU, captions by the vision model.
    analyze_concurrency: int = 1
    media_concurrency: int = 1
    media_min_free_bytes: int = 5 * 1024**3
    """A derived media layer is not attempted with less free disk space (plan 07-a3)."""
    whisper_model: str = "small"
    whisper_compute_type: str = "int8"
    whisper_cpu_threads: int = 4
    whisper_model_dir: Path = Path("/models/whisper")
    caption_concurrency: int = 4
    caption_max_shots: int = 200

    max_upload_bytes: int = 2 * 1024**3
    font_file: Path = Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")
    ffmpeg_bin: str = "ffmpeg"
    ffprobe_bin: str = "ffprobe"

    log_level: str = "INFO"


@lru_cache
def get_settings() -> Settings:
    return Settings()
