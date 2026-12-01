"""Background jobs (plan §7): rows in `jobs`, run in-process with per-kind concurrency.

Routes create the row (`queued`) and schedule `runner.run(job_id)` with FastAPI
BackgroundTasks. A message queue can later replace `InProcessJobRunner` without changing
callers or handlers.
"""

import asyncio
import logging
from collections.abc import Awaitable, Callable
from dataclasses import dataclass, field
from typing import Any, Protocol

from sqlalchemy import select, update
from sqlalchemy.ext.asyncio import AsyncSession

from app.db.models import JobRow, utcnow
from app.db.session import SessionFactory
from app.domain.types import new_uuid
from app.errors import NotFound

log = logging.getLogger(__name__)


class JobFailed(Exception):
    """Raised by a handler to fail its job with a stable code."""

    def __init__(self, code: str, message: str, details: dict[str, Any] | None = None):
        super().__init__(message)
        self.code = code
        self.message = message
        self.details = details or {}


@dataclass
class JobOutcome:
    result: dict[str, Any]
    output_key: str | None = None


@dataclass
class JobContext:
    """What a handler gets: the job row's data and a way to report progress."""

    job_id: str
    project_id: str
    input: dict[str, Any]
    report_progress: Callable[[float], Awaitable[None]]


Handler = Callable[[JobContext], Awaitable[JobOutcome]]


class JobRunner(Protocol):
    async def run(self, job_id: str) -> None: ...


async def create_job(
    session: AsyncSession, project_id: str, kind: str, job_input: dict[str, Any]
) -> JobRow:
    row = JobRow(id=new_uuid(), project_id=project_id, kind=kind, status="queued", input=job_input)
    session.add(row)
    await session.commit()
    return row


async def get_job(session: AsyncSession, job_id: str) -> JobRow:
    row = await session.get(JobRow, job_id, populate_existing=True)
    if row is None:
        raise NotFound(f"no job {job_id}", code="job_not_found")
    return row


async def list_jobs(session: AsyncSession, project_id: str) -> list[JobRow]:
    result = await session.execute(
        select(JobRow).where(JobRow.project_id == project_id).order_by(JobRow.created_at.desc())
    )
    return list(result.scalars())


async def fail_interrupted_jobs(session_factory: SessionFactory) -> int:
    """On startup: jobs left queued/running by a previous process can never finish."""
    async with session_factory() as session:
        result = await session.execute(
            update(JobRow)
            .where(JobRow.status.in_(["queued", "running"]))
            .values(
                status="failed",
                finished_at=utcnow(),
                error={"code": "interrupted", "message": "the server restarted during this job"},
            )
        )
        await session.commit()
        return int(result.rowcount)  # type: ignore[attr-defined]


@dataclass
class InProcessJobRunner:
    session_factory: SessionFactory
    handlers: dict[str, Handler]
    concurrency: dict[str, int]
    _semaphores: dict[str, asyncio.Semaphore] = field(default_factory=dict)

    def _semaphore(self, kind: str) -> asyncio.Semaphore:
        if kind not in self._semaphores:
            self._semaphores[kind] = asyncio.Semaphore(self.concurrency.get(kind, 1))
        return self._semaphores[kind]

    async def run(self, job_id: str) -> None:
        async with self.session_factory() as session:
            job = await get_job(session, job_id)
            kind, project_id, job_input = job.kind, job.project_id, dict(job.input)
        async with self._semaphore(kind):
            await self._set(job_id, status="running", started_at=utcnow(), progress=0.0)
            ctx = JobContext(job_id, project_id, job_input, self._progress_reporter(job_id))
            try:
                outcome = await self.handlers[kind](ctx)
            except JobFailed as err:
                await self._set(
                    job_id,
                    status="failed",
                    finished_at=utcnow(),
                    error={"code": err.code, "message": err.message, "details": err.details},
                )
                return
            except Exception as err:
                log.exception("job %s (%s) crashed", job_id, kind)
                await self._set(
                    job_id,
                    status="failed",
                    finished_at=utcnow(),
                    error={"code": "internal_error", "message": str(err) or type(err).__name__},
                )
                return
            await self._set(
                job_id,
                status="succeeded",
                finished_at=utcnow(),
                progress=1.0,
                result=outcome.result,
                output_key=outcome.output_key,
            )

    def _progress_reporter(self, job_id: str) -> Callable[[float], Awaitable[None]]:
        last_write = 0.0

        async def report(progress: float) -> None:
            nonlocal last_write
            now = asyncio.get_running_loop().time()
            if now - last_write >= 1.0:
                last_write = now
                await self._set(job_id, progress=max(0.0, min(1.0, progress)))

        return report

    async def _set(self, job_id: str, **values: Any) -> None:
        async with self.session_factory() as session:
            await session.execute(update(JobRow).where(JobRow.id == job_id).values(**values))
            await session.commit()
