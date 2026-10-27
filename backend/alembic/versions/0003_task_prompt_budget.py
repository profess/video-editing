"""per-task prompt budget for ranked tasks (plans/17, plans/00 D13)

Revision ID: 0003
Revises: 0002
Create Date: 2026-10-27
"""

from collections.abc import Sequence

import sqlalchemy as sa

from alembic import op

revision: str = "0003"
down_revision: str | None = "0002"
branch_labels: str | Sequence[str] | None = None
depends_on: str | Sequence[str] | None = None


def upgrade() -> None:
    op.add_column("tasks", sa.Column("max_prompt_chars", sa.Integer(), nullable=True))


def downgrade() -> None:
    op.drop_column("tasks", "max_prompt_chars")
