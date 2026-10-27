"""ranked queue and bot finish times (plans/08)

Revision ID: 0005
Revises: 0004
Create Date: 2026-10-27
"""

from collections.abc import Sequence

import sqlalchemy as sa

from alembic import op
from app.db import UTCDateTime

revision: str = "0005"
down_revision: str | None = "0004"
branch_labels: str | Sequence[str] | None = None
depends_on: str | Sequence[str] | None = None


def upgrade() -> None:
    op.create_table(
        "queue_entries",
        sa.Column("id", sa.Integer(), nullable=False),
        sa.Column("user_id", sa.Integer(), nullable=False),
        sa.Column("rating_at_join", sa.Integer(), nullable=False),
        sa.Column("joined_at", UTCDateTime(), nullable=False),
        sa.Column("last_seen_at", UTCDateTime(), nullable=False),
        sa.ForeignKeyConstraint(["user_id"], ["users.id"]),
        sa.PrimaryKeyConstraint("id"),
        sa.UniqueConstraint("user_id"),
    )
    op.create_index(op.f("ix_queue_entries_rating_at_join"), "queue_entries", ["rating_at_join"], unique=False)
    op.create_index(op.f("ix_queue_entries_joined_at"), "queue_entries", ["joined_at"], unique=False)
    op.add_column("match_players", sa.Column("bot_finish_at", UTCDateTime(), nullable=True))


def downgrade() -> None:
    op.drop_column("match_players", "bot_finish_at")
    op.drop_table("queue_entries")
