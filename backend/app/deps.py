"""The application's shared dependencies, built once in the lifespan and stored on app.state."""

import asyncio
from collections.abc import AsyncIterator, Coroutine
from dataclasses import dataclass, field
from typing import Any

from fastapi import Request
from sqlalchemy.ext.asyncio import AsyncSession

from app.agent.llm import LLMClient
from app.config import Settings
from app.db.session import SessionFactory
from app.jobs.runner import JobRunner
from app.media.analysis.transcript import Transcriber
from app.render.client import RendererClient
from app.storage.base import Storage


@dataclass
class AppDeps:
    settings: Settings
    session_factory: SessionFactory
    storage: Storage
    llm: LLMClient
    runner: JobRunner
    vision_llm: LLMClient
    """Captions shots in the footage index (plan 03)."""
    transcriber: Transcriber
    renderer: RendererClient
    """The export renderer service (plans/07-a2); used when EXPORT_RENDERER=compositor."""
    background: set["asyncio.Task[Any]"] = field(default_factory=set)
    """Tasks started outside a request (startup backfill), kept so they aren't collected."""

    def start_background(self, work: Coroutine[Any, Any, Any]) -> None:
        task = asyncio.create_task(work)
        self.background.add(task)
        task.add_done_callback(self.background.discard)

    async def cancel_background(self) -> None:
        for task in list(self.background):
            task.cancel()
        await asyncio.gather(*self.background, return_exceptions=True)


def get_deps(request: Request) -> AppDeps:
    deps: AppDeps = request.app.state.deps
    return deps


async def get_session(request: Request) -> AsyncIterator[AsyncSession]:
    async with get_deps(request).session_factory() as session:
        yield session
