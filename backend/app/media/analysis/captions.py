"""Captions layer: one sentence per shot from a vision model (plan 03 §4.3).

Each shot is shown to the model as 4 frames in time order (at 1/8, 3/8, 5/8, 7/8 of the shot),
sent as separate images in one message.
"""

import asyncio
import base64
import logging
import re

from app.agent.llm import LLMClient, LLMError, Message
from app.domain.footage import CaptionsData, Shot
from app.domain.types import Ms
from app.media.analysis.base import AnalysisAsset, AnalysisError, LayerOutcome
from app.media.frames import FrameUnavailable, grab_frame

log = logging.getLogger(__name__)

VERSION = 1
FRAMES_PER_SHOT = 4
FRAME_WIDTH = 384
MAX_CAPTION_CHARS = 300
PROMPT = (
    "These are 4 frames in time order from one shot of a video. In one sentence of at most "
    "25 words, describe what is visible and what happens. No preamble."
)


def sample_times(shot: Shot) -> list[Ms]:
    length = shot.end_ms - shot.start_ms
    return [
        Ms(shot.start_ms + (length * (2 * k + 1)) // (2 * FRAMES_PER_SHOT))
        for k in range(FRAMES_PER_SHOT)
    ]


def caption_messages(images: list[bytes]) -> list[Message]:
    parts: list[dict[str, object]] = [{"type": "text", "text": PROMPT}]
    for jpeg in images:
        url = "data:image/jpeg;base64," + base64.b64encode(jpeg).decode()
        parts.append({"type": "image_url", "image_url": {"url": url}})
    return [{"role": "user", "content": parts}]


def clean_caption(text: str | None) -> str | None:
    """One line, no wrapping quotes, bounded length; None if empty."""
    if not text:
        return None
    line = re.sub(r"\s+", " ", text).strip().strip("\"'“”").strip()
    return line[:MAX_CAPTION_CHARS] or None


async def caption_shots(
    ffmpeg_bin: str,
    llm: LLMClient,
    asset: AnalysisAsset,
    shots: list[Shot],
    concurrency: int,
    max_shots: int,
) -> LayerOutcome:
    """Caption up to `max_shots` shots; a failed shot gets None. Fails only if all fail."""
    limit = asyncio.Semaphore(max(1, concurrency))
    errors: list[str] = []

    async def caption(shot: Shot) -> str | None:
        async with limit:
            try:
                images = [
                    await grab_frame(ffmpeg_bin, asset.path, t, FRAME_WIDTH)
                    for t in sample_times(shot)
                ]
                response = await llm.complete(caption_messages(images))
            except (FrameUnavailable, LLMError) as err:
                log.warning(
                    "caption failed for %s at %d ms: %s", asset.asset_id, shot.start_ms, err
                )
                errors.append(str(err))
                return None
            return clean_caption(response.content)

    targets = shots[:max_shots]
    captions: list[str | None] = list(await asyncio.gather(*(caption(s) for s in targets)))
    captions += [None] * (len(shots) - len(targets))
    if targets and all(c is None for c in captions):
        reason = errors[0] if errors else "the model returned no captions"
        raise AnalysisError(f"no shot could be captioned: {reason}"[:400])
    return LayerOutcome.ready(CaptionsData(captions=captions))
