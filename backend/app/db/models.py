"""SQLAlchemy models: the sprint 1 tables (plan 01 §4.1) and asset_analyses (plan 03 §4.2).

MySQL only."""

from datetime import UTC, datetime
from typing import Any

from sqlalchemy import (
    JSON,
    BigInteger,
    Boolean,
    Enum,
    Float,
    ForeignKey,
    Index,
    Integer,
    String,
    UniqueConstraint,
    true,
)
from sqlalchemy.dialects.mysql import DATETIME
from sqlalchemy.orm import DeclarativeBase, Mapped, mapped_column

DateTime6 = DATETIME(fsp=6)


def utcnow() -> datetime:
    return datetime.now(UTC).replace(tzinfo=None)


class Base(DeclarativeBase):
    pass


class ProjectRow(Base):
    __tablename__ = "projects"

    id: Mapped[str] = mapped_column(String(36), primary_key=True)
    name: Mapped[str] = mapped_column(String(200))
    document: Mapped[dict[str, Any]] = mapped_column(JSON)
    version: Mapped[int] = mapped_column(Integer, default=1)
    history_head: Mapped[int] = mapped_column(Integer, default=0)
    created_at: Mapped[datetime] = mapped_column(DateTime6, default=utcnow)
    updated_at: Mapped[datetime] = mapped_column(DateTime6, default=utcnow, onupdate=utcnow)


class AssetRow(Base):
    __tablename__ = "assets"

    id: Mapped[str] = mapped_column(String(36), primary_key=True)
    project_id: Mapped[str] = mapped_column(
        String(36), ForeignKey("projects.id", ondelete="CASCADE"), index=True
    )
    original_filename: Mapped[str] = mapped_column(String(255))
    original_key: Mapped[str] = mapped_column(String(512))
    size_bytes: Mapped[int] = mapped_column(BigInteger)
    duration_ms: Mapped[int] = mapped_column(Integer)
    width: Mapped[int] = mapped_column(Integer)
    height: Mapped[int] = mapped_column(Integer)
    fps_num: Mapped[int] = mapped_column(Integer)
    fps_den: Mapped[int] = mapped_column(Integer)
    has_audio: Mapped[bool] = mapped_column(Boolean)
    has_video: Mapped[bool] = mapped_column(Boolean, default=True, server_default=true())
    created_at: Mapped[datetime] = mapped_column(DateTime6, default=utcnow)


class HistoryRow(Base):
    __tablename__ = "project_history"
    __table_args__ = (UniqueConstraint("project_id", "seq", name="uq_history_project_seq"),)

    id: Mapped[int] = mapped_column(BigInteger, primary_key=True, autoincrement=True)
    project_id: Mapped[str] = mapped_column(
        String(36), ForeignKey("projects.id", ondelete="CASCADE")
    )
    seq: Mapped[int] = mapped_column(Integer)
    actor: Mapped[str] = mapped_column(Enum("user", "agent", name="history_actor"))
    agent_job_id: Mapped[str | None] = mapped_column(String(36), nullable=True)
    operations: Mapped[list[dict[str, Any]]] = mapped_column(JSON)
    document_before: Mapped[dict[str, Any]] = mapped_column(JSON)
    document_after: Mapped[dict[str, Any]] = mapped_column(JSON)
    created_at: Mapped[datetime] = mapped_column(DateTime6, default=utcnow)


class JobRow(Base):
    __tablename__ = "jobs"
    __table_args__ = (
        Index("ix_jobs_project_created", "project_id", "created_at"),
        Index("ix_jobs_status", "status"),
    )

    id: Mapped[str] = mapped_column(String(36), primary_key=True)
    project_id: Mapped[str] = mapped_column(
        String(36), ForeignKey("projects.id", ondelete="CASCADE")
    )
    kind: Mapped[str] = mapped_column(Enum("agent", "export", "analyze", "media", name="job_kind"))
    status: Mapped[str] = mapped_column(
        Enum("queued", "running", "succeeded", "failed", name="job_status"), default="queued"
    )
    progress: Mapped[float | None] = mapped_column(Float, nullable=True)
    input: Mapped[dict[str, Any]] = mapped_column(JSON)
    result: Mapped[dict[str, Any] | None] = mapped_column(JSON, nullable=True)
    error: Mapped[dict[str, Any] | None] = mapped_column(JSON, nullable=True)
    output_key: Mapped[str | None] = mapped_column(String(512), nullable=True)
    created_at: Mapped[datetime] = mapped_column(DateTime6, default=utcnow)
    started_at: Mapped[datetime | None] = mapped_column(DateTime6, nullable=True)
    finished_at: Mapped[datetime | None] = mapped_column(DateTime6, nullable=True)


class AnalysisRow(Base):
    """One layer of one asset's footage index (plan 03 §4.2). `data` is set only when ready."""

    __tablename__ = "asset_analyses"

    asset_id: Mapped[str] = mapped_column(
        String(36), ForeignKey("assets.id", ondelete="CASCADE"), primary_key=True
    )
    layer: Mapped[str] = mapped_column(
        Enum("silences", "transcript", "shots", "captions", name="analysis_layer"),
        primary_key=True,
    )
    status: Mapped[str] = mapped_column(
        Enum("pending", "running", "ready", "failed", "skipped", name="analysis_status")
    )
    analyzer_version: Mapped[int] = mapped_column(Integer, default=0)
    data: Mapped[dict[str, Any] | None] = mapped_column(JSON, nullable=True)
    error: Mapped[str | None] = mapped_column(String(500), nullable=True)
    updated_at: Mapped[datetime] = mapped_column(DateTime6, default=utcnow, onupdate=utcnow)


class MediaRow(Base):
    """One derived media layer of one asset (plan 07-a3). `data` is set only when ready."""

    __tablename__ = "asset_media"

    asset_id: Mapped[str] = mapped_column(
        String(36), ForeignKey("assets.id", ondelete="CASCADE"), primary_key=True
    )
    layer: Mapped[str] = mapped_column(
        Enum("proxy", "intermediate", name="media_layer"), primary_key=True
    )
    status: Mapped[str] = mapped_column(
        Enum("pending", "running", "ready", "failed", name="media_status")
    )
    version: Mapped[int] = mapped_column(Integer, default=0)
    data: Mapped[dict[str, Any] | None] = mapped_column(JSON, nullable=True)
    error: Mapped[str | None] = mapped_column(String(1000), nullable=True)
    updated_at: Mapped[datetime] = mapped_column(DateTime6, default=utcnow, onupdate=utcnow)
