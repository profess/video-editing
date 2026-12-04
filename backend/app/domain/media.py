"""Derived media per asset (plan 07-a3): a low-res proxy for the editor preview and a
full-quality, browser-decodable intermediate for exports. Made by the `media` job."""

from typing import Literal

from pydantic import BaseModel

MediaLayerName = Literal["proxy", "intermediate"]
MEDIA_LAYERS: tuple[MediaLayerName, ...] = ("proxy", "intermediate")
"""Run order: the proxy first, so the preview improves sooner."""

MediaStatus = Literal["pending", "running", "ready", "failed"]


class ProxyData(BaseModel):
    key: str
    width: int
    height: int
    size_bytes: int
    fps_num: int = 0
    """The proxy's constant rate (equal to the intermediate's); 0 for v1 proxies and
    audio-only assets (plans/07-a4-0)."""
    fps_den: int = 0
    """0 for v1 proxies and audio-only assets."""
    frame_count: int = 0
    """Equal to the intermediate's; 0 for v1 proxies and audio-only assets."""


class IntermediateData(BaseModel):
    video_key: str | None
    """None for audio-only assets (plans/07-a2)."""
    audio_key: str | None
    """16-bit PCM WAV, 48 kHz stereo; None when the asset has no audio."""
    width: int
    height: int
    fps_num: int
    fps_den: int
    frame_count: int
    size_bytes: int
    """Video plus audio sidecar."""
