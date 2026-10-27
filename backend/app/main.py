import asyncio
import logging
from contextlib import asynccontextmanager

from fastapi import Depends, FastAPI
from fastapi.middleware.cors import CORSMiddleware
from sqlalchemy import text
from sqlalchemy.orm import Session

from app import jobs
from app.config import DEFAULT_JWT_SECRET, settings
from app.db import SessionLocal, get_db
from app.judging import INFLIGHT, judge_match
from app.llm import LLMClient, get_llm, provider_status
from app.realtime import hub
from app.routers import admin, auth, labels, matches, players, queue, tasks, ws

logging.basicConfig(level=logging.INFO)

if settings.env == "production" and settings.jwt_secret == DEFAULT_JWT_SECRET:
    raise RuntimeError("JWT_SECRET must be set in production")

# Strong references to background judge tasks so they aren't garbage-collected mid-run.
_tasks: set[asyncio.Task] = set()


def _start_judging(match_id: int) -> None:
    task = asyncio.create_task(judge_match(match_id, SessionLocal, get_llm()))
    _tasks.add(task)
    task.add_done_callback(_tasks.discard)


@asynccontextmanager
async def lifespan(_: FastAPI):
    # One background loop per process: deadline sweeper + judging recovery (plans/07). Tests turn it off and
    # call the sweep functions directly.
    hub.bind(asyncio.get_running_loop())
    loop = None
    if settings.background_jobs:
        loop = asyncio.create_task(jobs.run_forever(SessionLocal, _start_judging, INFLIGHT))
    yield
    if loop:
        loop.cancel()


app = FastAPI(title="Prompt Arena API", lifespan=lifespan)

if settings.env == "development":
    # Only the Vite dev server needs CORS; in Docker nginx serves UI and API from one origin.
    app.add_middleware(
        CORSMiddleware,
        allow_origins=settings.cors_origins,
        allow_methods=["*"],
        allow_headers=["*"],
    )

app.include_router(auth.router)
app.include_router(tasks.router)
app.include_router(matches.router)
app.include_router(queue.router)
app.include_router(players.router)
app.include_router(admin.router)
app.include_router(labels.router)
app.include_router(ws.router)


@app.get("/api/health")
def health(deep: bool = False, db: Session = Depends(get_db), llm: LLMClient = Depends(get_llm)) -> dict:
    """Database check always; `?deep=1` also checks the LLM provider (used by the deploy smoke test)."""
    db.execute(text("SELECT 1"))
    out = {"status": "ok", "llm_fake": settings.llm_fake, "executor_model": settings.llm_executor_model}
    if deep:
        out["llm"] = provider_status(llm)
        if out["llm"] not in ("ok", "fake"):
            out["status"] = "degraded"
    return out
