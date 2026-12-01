"""Derived media: asset_media table and the media job kind (plan 07-a3 §4.1).

Revision ID: 0004
Revises: 0003
"""

import sqlalchemy as sa
from sqlalchemy.dialects import mysql

from alembic import op

revision = "0004"
down_revision = "0003"
branch_labels = None
depends_on = None

DT6 = mysql.DATETIME(fsp=6)
OLD_KINDS = sa.Enum("agent", "export", "analyze", name="job_kind")
NEW_KINDS = sa.Enum("agent", "export", "analyze", "media", name="job_kind")


def upgrade() -> None:
    op.create_table(
        "asset_media",
        sa.Column(
            "asset_id",
            sa.String(36),
            sa.ForeignKey("assets.id", ondelete="CASCADE"),
            primary_key=True,
        ),
        sa.Column("layer", sa.Enum("proxy", "intermediate", name="media_layer"), primary_key=True),
        sa.Column(
            "status",
            sa.Enum("pending", "running", "ready", "failed", name="media_status"),
            nullable=False,
        ),
        sa.Column("version", sa.Integer, nullable=False),
        sa.Column("data", sa.JSON, nullable=True),
        sa.Column("error", sa.String(1000), nullable=True),
        sa.Column("updated_at", DT6, nullable=False),
        mysql_charset="utf8mb4",
    )
    op.alter_column("jobs", "kind", existing_type=OLD_KINDS, type_=NEW_KINDS, nullable=False)


def downgrade() -> None:
    op.execute("DELETE FROM jobs WHERE kind = 'media'")
    op.alter_column("jobs", "kind", existing_type=NEW_KINDS, type_=OLD_KINDS, nullable=False)
    op.drop_table("asset_media")
