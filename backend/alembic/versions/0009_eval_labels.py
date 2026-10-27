"""eval_labels: blind human judgments for evaluation (plans/14 E5, E6)

Revision ID: 0009
Revises: 0008
Create Date: 2026-10-27
"""

from collections.abc import Sequence

import sqlalchemy as sa

from alembic import op
from app.db import UTCDateTime

revision: str = "0009"
down_revision: str | None = "0008"
branch_labels: str | Sequence[str] | None = None
depends_on: str | Sequence[str] | None = None


def upgrade() -> None:
    op.create_table(
        "eval_labels",
        sa.Column("id", sa.Integer(), nullable=False),
        sa.Column("labeler_id", sa.Integer(), nullable=False),
        sa.Column("kind", sa.String(length=16), nullable=False),
        sa.Column("match_id", sa.Integer(), nullable=False),
        sa.Column("case_id", sa.Integer(), nullable=False),
        sa.Column("a_user_id", sa.Integer(), nullable=False),
        sa.Column("b_user_id", sa.Integer(), nullable=False),
        sa.Column("winner", sa.String(length=4), nullable=False),
        sa.Column("created_at", UTCDateTime(), nullable=False),
        sa.CheckConstraint("kind IN ('ranked','creative')", name="eval_label_kind"),
        sa.CheckConstraint("winner IN ('A','B','tie')", name="eval_label_winner"),
        sa.ForeignKeyConstraint(["labeler_id"], ["users.id"]),
        sa.ForeignKeyConstraint(["match_id"], ["matches.id"]),
        sa.ForeignKeyConstraint(["a_user_id"], ["users.id"]),
        sa.ForeignKeyConstraint(["b_user_id"], ["users.id"]),
        sa.PrimaryKeyConstraint("id"),
        sa.UniqueConstraint("labeler_id", "kind", "match_id", "case_id"),
    )
    op.create_index(op.f("ix_eval_labels_match_id"), "eval_labels", ["match_id"], unique=False)


def downgrade() -> None:
    op.drop_table("eval_labels")
