"""The application's shared dependencies, built once in the lifespan and stored on app.state."""

from collections.abc import AsyncIterator
from dataclasses import dataclass

from fastapi import Request
from sqlalchemy.ext.asyncio import AsyncSession

from app.agent.llm import LLMClient
from app.config import Settings
from app.db.session import SessionFactory
from app.jobs.runner import JobRunner
from app.media.analysis.transcript import Transcriber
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


def get_deps(request: Request) -> AppDeps:
    deps: AppDeps = request.app.state.deps
    return deps


async def get_session(request: Request) -> AsyncIterator[AsyncSession]:
    async with get_deps(request).session_factory() as session:
        yield session
