"""match lifecycle: deadlines, forfeit/void, auto-submitted drafts (plans/07)

Revision ID: 0002
Revises: 0001
Create Date: 2026-10-27
"""

from collections.abc import Sequence

import sqlalchemy as sa

from alembic import op
from app.db import UTCDateTime

revision: str = "0002"
down_revision: str | None = "0001"
branch_labels: str | Sequence[str] | None = None
depends_on: str | Sequence[str] | None = None

OLD = "status IN ('writing', 'judging', 'complete', 'judge_failed')"
NEW = "status IN ('writing', 'judging', 'complete', 'judge_failed', 'forfeit', 'void')"


def upgrade() -> None:
    op.add_column("matches", sa.Column("deadline", UTCDateTime(), nullable=True))
    op.add_column("matches", sa.Column("judging_started_at", UTCDateTime(), nullable=True))
    op.add_column("match_players", sa.Column("auto_submitted", sa.Boolean(), server_default=sa.false(), nullable=False))
    op.drop_constraint("match_status", "matches", type_="check")
    op.create_check_constraint("match_status", "matches", NEW)


def downgrade() -> None:
    op.drop_constraint("match_status", "matches", type_="check")
    op.create_check_constraint("match_status", "matches", OLD)
    op.drop_column("match_players", "auto_submitted")
    op.drop_column("matches", "judging_started_at")
    op.drop_column("matches", "deadline")
