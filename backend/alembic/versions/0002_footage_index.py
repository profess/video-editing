"""Footage index: asset_analyses table and the analyze job kind (plan 03 §4.2).

Revision ID: 0002
Revises: 0001
"""

import sqlalchemy as sa
from sqlalchemy.dialects import mysql

from alembic import op

revision = "0002"
down_revision = "0001"
branch_labels = None
depends_on = None

DT6 = mysql.DATETIME(fsp=6)
OLD_KINDS = sa.Enum("agent", "export", name="job_kind")
NEW_KINDS = sa.Enum("agent", "export", "analyze", name="job_kind")


def upgrade() -> None:
    op.create_table(
        "asset_analyses",
        sa.Column(
            "asset_id",
            sa.String(36),
            sa.ForeignKey("assets.id", ondelete="CASCADE"),
            primary_key=True,
        ),
        sa.Column(
            "layer",
            sa.Enum("silences", "transcript", "shots", "captions", name="analysis_layer"),
            primary_key=True,
        ),
        sa.Column(
            "status",
            sa.Enum("pending", "running", "ready", "failed", "skipped", name="analysis_status"),
            nullable=False,
        ),
        sa.Column("analyzer_version", sa.Integer, nullable=False),
        sa.Column("data", sa.JSON, nullable=True),
        sa.Column("error", sa.String(500), nullable=True),
        sa.Column("updated_at", DT6, nullable=False),
        mysql_charset="utf8mb4",
    )
    op.alter_column("jobs", "kind", existing_type=OLD_KINDS, type_=NEW_KINDS, nullable=False)


def downgrade() -> None:
    op.execute("DELETE FROM jobs WHERE kind = 'analyze'")
    op.alter_column("jobs", "kind", existing_type=NEW_KINDS, type_=OLD_KINDS, nullable=False)
    op.drop_table("asset_analyses")
