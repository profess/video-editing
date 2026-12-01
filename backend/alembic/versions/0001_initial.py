"""Initial schema: projects, assets, project_history, jobs (plan §4.1).

Revision ID: 0001
Revises:
"""

import sqlalchemy as sa
from sqlalchemy.dialects import mysql

from alembic import op

revision = "0001"
down_revision = None
branch_labels = None
depends_on = None

DT6 = mysql.DATETIME(fsp=6)


def upgrade() -> None:
    op.create_table(
        "projects",
        sa.Column("id", sa.String(36), primary_key=True),
        sa.Column("name", sa.String(200), nullable=False),
        sa.Column("document", sa.JSON, nullable=False),
        sa.Column("version", sa.Integer, nullable=False),
        sa.Column("history_head", sa.Integer, nullable=False),
        sa.Column("created_at", DT6, nullable=False),
        sa.Column("updated_at", DT6, nullable=False),
        mysql_charset="utf8mb4",
    )
    op.create_table(
        "assets",
        sa.Column("id", sa.String(36), primary_key=True),
        sa.Column(
            "project_id",
            sa.String(36),
            sa.ForeignKey("projects.id", ondelete="CASCADE"),
            nullable=False,
        ),
        sa.Column("original_filename", sa.String(255), nullable=False),
        sa.Column("original_key", sa.String(512), nullable=False),
        sa.Column("size_bytes", sa.BigInteger, nullable=False),
        sa.Column("duration_ms", sa.Integer, nullable=False),
        sa.Column("width", sa.Integer, nullable=False),
        sa.Column("height", sa.Integer, nullable=False),
        sa.Column("fps_num", sa.Integer, nullable=False),
        sa.Column("fps_den", sa.Integer, nullable=False),
        sa.Column("has_audio", sa.Boolean, nullable=False),
        sa.Column("created_at", DT6, nullable=False),
        mysql_charset="utf8mb4",
    )
    op.create_index("ix_assets_project_id", "assets", ["project_id"])
    op.create_table(
        "project_history",
        sa.Column("id", sa.BigInteger, primary_key=True, autoincrement=True),
        sa.Column(
            "project_id",
            sa.String(36),
            sa.ForeignKey("projects.id", ondelete="CASCADE"),
            nullable=False,
        ),
        sa.Column("seq", sa.Integer, nullable=False),
        sa.Column("actor", sa.Enum("user", "agent", name="history_actor"), nullable=False),
        sa.Column("agent_job_id", sa.String(36), nullable=True),
        sa.Column("operations", sa.JSON, nullable=False),
        sa.Column("document_before", sa.JSON, nullable=False),
        sa.Column("document_after", sa.JSON, nullable=False),
        sa.Column("created_at", DT6, nullable=False),
        sa.UniqueConstraint("project_id", "seq", name="uq_history_project_seq"),
        mysql_charset="utf8mb4",
    )
    op.create_table(
        "jobs",
        sa.Column("id", sa.String(36), primary_key=True),
        sa.Column(
            "project_id",
            sa.String(36),
            sa.ForeignKey("projects.id", ondelete="CASCADE"),
            nullable=False,
        ),
        sa.Column("kind", sa.Enum("agent", "export", name="job_kind"), nullable=False),
        sa.Column(
            "status",
            sa.Enum("queued", "running", "succeeded", "failed", name="job_status"),
            nullable=False,
        ),
        sa.Column("progress", sa.Float, nullable=True),
        sa.Column("input", sa.JSON, nullable=False),
        sa.Column("result", sa.JSON, nullable=True),
        sa.Column("error", sa.JSON, nullable=True),
        sa.Column("output_key", sa.String(512), nullable=True),
        sa.Column("created_at", DT6, nullable=False),
        sa.Column("started_at", DT6, nullable=True),
        sa.Column("finished_at", DT6, nullable=True),
        mysql_charset="utf8mb4",
    )
    op.create_index("ix_jobs_project_created", "jobs", ["project_id", "created_at"])
    op.create_index("ix_jobs_status", "jobs", ["status"])


def downgrade() -> None:
    op.drop_table("jobs")
    op.drop_table("project_history")
    op.drop_table("assets")
    op.drop_table("projects")
