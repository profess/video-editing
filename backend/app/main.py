import logging

from fastapi import FastAPI
from fastapi.middleware.cors import CORSMiddleware
from sqlalchemy import text

from app.config import DEFAULT_JWT_SECRET, settings
from app.db import engine
from app.routers import admin, auth, matches, tasks

logging.basicConfig(level=logging.INFO)

if settings.env == "production" and settings.jwt_secret == DEFAULT_JWT_SECRET:
    raise RuntimeError("JWT_SECRET must be set in production")

app = FastAPI(title="Prompt Arena API")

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
app.include_router(admin.router)


@app.get("/api/health")
def health() -> dict:
    with engine.connect() as conn:
        conn.execute(text("SELECT 1"))
    return {"status": "ok", "llm_fake": settings.llm_fake, "executor_model": settings.llm_executor_model}
