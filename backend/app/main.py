"""FastAPI application factory and lifespan (DB, storage, LLMs, job runner, recovery)."""

import logging
from collections.abc import AsyncIterator
from contextlib import asynccontextmanager

from fastapi import FastAPI

from app.agent.llm import LLMClient, NRPClient
from app.api import capabilities, edits, internal, jobs, projects, upload_rules
from app.api.errors import install_error_handlers
from app.config import Settings, get_settings
from app.db.session import make_engine, make_session_factory
from app.deps import AppDeps
from app.jobs.handlers import make_handlers
from app.jobs.runner import InProcessJobRunner, fail_interrupted_jobs
from app.media.analysis.transcript import Transcriber, WhisperTranscriber
from app.render.client import HttpRendererClient, RendererClient
from app.services.analysis import fail_interrupted_analyses
from app.services.media import queue_missing_media
from app.storage.base import Storage
from app.storage.local import LocalStorage

log = logging.getLogger(__name__)


def create_app(
    settings: Settings | None = None,
    *,
    llm: LLMClient | None = None,
    vision_llm: LLMClient | None = None,
    transcriber: Transcriber | None = None,
    storage: Storage | None = None,
    renderer: RendererClient | None = None,
) -> FastAPI:
    """Build the app. Tests pass their own settings, fake LLMs and transcriber, and temp
    storage."""
    settings = settings or get_settings()
    logging.basicConfig(level=settings.log_level)

    @asynccontextmanager
    async def lifespan(app: FastAPI) -> AsyncIterator[None]:
        engine = make_engine(settings.database_url)
        session_factory = make_session_factory(engine)
        deps_holder: list[AppDeps] = []
        runner = InProcessJobRunner(
            session_factory=session_factory,
            handlers=make_handlers(lambda: deps_holder[0]),
            concurrency={
                "agent": settings.agent_concurrency,
                "export": settings.export_concurrency,
                "analyze": settings.analyze_concurrency,
                "media": settings.media_concurrency,
            },
        )
        deps = AppDeps(
            settings=settings,
            session_factory=session_factory,
            storage=storage or LocalStorage(settings.data_dir),
            llm=llm
            or NRPClient(
                settings.nrp_base_url,
                settings.nrp_api_key,
                settings.llm_agent_model,
                settings.llm_request_timeout_s,
            ),
            runner=runner,
            vision_llm=vision_llm
            or NRPClient(
                settings.nrp_base_url,
                settings.nrp_api_key,
                settings.llm_vision_model,
                settings.llm_request_timeout_s,
            ),
            transcriber=transcriber
            or WhisperTranscriber(
                settings.whisper_model,
                settings.whisper_compute_type,
                settings.whisper_cpu_threads,
                settings.whisper_model_dir,
            ),
            renderer=renderer or HttpRendererClient(settings.renderer_url),
        )
        deps_holder.append(deps)
        app.state.deps = deps
        interrupted = await fail_interrupted_jobs(session_factory)
        if interrupted:
            log.warning("marked %d interrupted job(s) as failed", interrupted)
        layers = await fail_interrupted_analyses(session_factory)
        if layers:
            log.warning("marked %d interrupted analysis layer(s) as failed", layers)
        backfill = await queue_missing_media(session_factory)
        for job_id in backfill:
            deps.start_background(runner.run(job_id))
        if backfill:
            log.info("queued derived media for %d asset(s)", len(backfill))
        yield
        await deps.cancel_background()
        await engine.dispose()

    app = FastAPI(title="Agentic Video Editor", version="0.1.0", lifespan=lifespan)
    install_error_handlers(app)
    app.include_router(projects.router)
    app.include_router(edits.router)
    app.include_router(jobs.router)
    app.include_router(capabilities.router)
    app.include_router(upload_rules.router)
    app.include_router(internal.router)
    return app


app = create_app()
