"""Elo: rating history, games played, per-match deltas (plans/09)

Revision ID: 0006
Revises: 0005
Create Date: 2026-10-27
"""

from collections.abc import Sequence

import sqlalchemy as sa

from alembic import op
from app.db import UTCDateTime

revision: str = "0006"
down_revision: str | None = "0005"
branch_labels: str | Sequence[str] | None = None
depends_on: str | Sequence[str] | None = None


def upgrade() -> None:
    op.add_column("users", sa.Column("games_played", sa.Integer(), server_default="0", nullable=False))
    op.add_column("matches", sa.Column("rated_at", UTCDateTime(), nullable=True))
    op.add_column("match_players", sa.Column("rating_before", sa.Integer(), nullable=True))
    op.add_column("match_players", sa.Column("elo_delta", sa.Integer(), nullable=True))
    op.create_table(
        "rating_history",
        sa.Column("id", sa.Integer(), nullable=False),
        sa.Column("user_id", sa.Integer(), nullable=False),
        sa.Column("match_id", sa.Integer(), nullable=False),
        sa.Column("old_rating", sa.Integer(), nullable=False),
        sa.Column("new_rating", sa.Integer(), nullable=False),
        sa.Column("k_factor", sa.Integer(), nullable=False),
        sa.Column("created_at", UTCDateTime(), nullable=False),
        sa.ForeignKeyConstraint(["match_id"], ["matches.id"]),
        sa.ForeignKeyConstraint(["user_id"], ["users.id"]),
        sa.PrimaryKeyConstraint("id"),
        sa.UniqueConstraint("user_id", "match_id"),
    )
    op.create_index(op.f("ix_rating_history_user_id"), "rating_history", ["user_id"], unique=False)


def downgrade() -> None:
    op.drop_table("rating_history")
    op.drop_column("match_players", "elo_delta")
    op.drop_column("match_players", "rating_before")
    op.drop_column("matches", "rated_at")
    op.drop_column("users", "games_played")
