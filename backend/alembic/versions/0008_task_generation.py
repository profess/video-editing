"""task generation: runs, task provenance, embeddings (plans/06)

Revision ID: 0008
Revises: 0007
Create Date: 2026-10-27
"""

from collections.abc import Sequence

import sqlalchemy as sa

from alembic import op
from app.config import settings
from app.db import UTCDateTime, Vector

revision: str = "0008"
down_revision: str | None = "0007"
branch_labels: str | Sequence[str] | None = None
depends_on: str | Sequence[str] | None = None


def upgrade() -> None:
    op.add_column("tasks", sa.Column("source", sa.String(length=16), server_default="handwritten", nullable=False))
    op.add_column("tasks", sa.Column("generation_run_id", sa.Integer(), nullable=True))
    op.add_column("tasks", sa.Column("reject_reason", sa.Text(), nullable=True))
    op.add_column("tasks", sa.Column("reference_solution", sa.Text(), nullable=True))
    op.add_column("tasks", sa.Column("embedding", Vector(settings.llm_embed_dims), nullable=True))
    op.create_index(op.f("ix_tasks_generation_run_id"), "tasks", ["generation_run_id"], unique=False)
    op.create_table(
        "generation_runs",
        sa.Column("id", sa.Integer(), nullable=False),
        sa.Column("model", sa.String(length=64), nullable=False),
        sa.Column("prompt_version", sa.String(length=16), nullable=False),
        sa.Column("started_at", UTCDateTime(), nullable=False),
        sa.Column("finished_at", UTCDateTime(), nullable=True),
        sa.Column("outcome", sa.String(length=16), nullable=False),
        sa.Column("reason", sa.Text(), nullable=True),
        sa.Column("task_id", sa.Integer(), nullable=True),
        sa.Column("tool_calls", sa.Integer(), nullable=False),
        sa.Column("details", sa.JSON(), nullable=False),
        sa.CheckConstraint("outcome IN ('running','accepted','rejected','error')", name="generation_outcome"),
        sa.ForeignKeyConstraint(["task_id"], ["tasks.id"]),
        sa.PrimaryKeyConstraint("id"),
    )


def downgrade() -> None:
    op.drop_table("generation_runs")
    op.drop_index(op.f("ix_tasks_generation_run_id"), table_name="tasks")
    for col in ("embedding", "reference_solution", "reject_reason", "generation_run_id", "source"):
        op.drop_column("tasks", col)
