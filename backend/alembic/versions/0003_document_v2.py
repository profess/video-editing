"""Document schema v2: rewrite every stored document (plans/07-a1 §4.3). Data only, no DDL.

Rewrites `projects.document`, `project_history.document_before/after`, and the snapshot in
export jobs' `input.document`. Pure transforms live in `app.domain.migrations`.

Revision ID: 0003
Revises: 0002
"""

import json
from collections.abc import Callable
from typing import Any

import sqlalchemy as sa

from alembic import op
from app.domain.migrations import downgrade_v2_to_v1, upgrade_document

revision = "0003"
down_revision = "0002"
branch_labels = None
depends_on = None

BATCH = 100
Transform = Callable[[dict[str, Any]], dict[str, Any]]


def _loads(value: Any) -> Any:
    return json.loads(value) if isinstance(value, str | bytes) else value


def _rewrite(table: str, key: str, columns: list[str], transform: Transform) -> None:
    """Apply `transform` to the JSON in `columns` of every row, in batches by primary key."""
    bind = op.get_bind()
    last: Any = None
    while True:
        where = f"WHERE {key} > :last " if last is not None else ""
        rows = bind.execute(
            sa.text(
                f"SELECT {key}, {', '.join(columns)} FROM {table} {where}"
                f"ORDER BY {key} LIMIT {BATCH}"
            ),
            {"last": last},
        ).fetchall()
        if not rows:
            return
        for row in rows:
            values = {col: transform(_loads(row[i + 1])) for i, col in enumerate(columns)}
            sets = ", ".join(f"{col} = :{col}" for col in columns)
            bind.execute(
                sa.text(f"UPDATE {table} SET {sets} WHERE {key} = :key"),
                {**{col: json.dumps(v) for col, v in values.items()}, "key": row[0]},
            )
        last = rows[-1][0]


def _in_job_input(transform: Transform) -> Transform:
    def apply(job_input: dict[str, Any]) -> dict[str, Any]:
        if isinstance(job_input, dict) and isinstance(job_input.get("document"), dict):
            return {**job_input, "document": transform(job_input["document"])}
        return job_input

    return apply


def _run(transform: Transform) -> None:
    _rewrite("projects", "id", ["document"], transform)
    _rewrite("project_history", "id", ["document_before", "document_after"], transform)
    _rewrite("jobs", "id", ["input"], _in_job_input(transform))


def _downgrade_if_v2(raw: dict[str, Any]) -> dict[str, Any]:
    return downgrade_v2_to_v1(raw) if raw.get("schema_version") == 2 else raw


def upgrade() -> None:
    _run(upgrade_document)


def downgrade() -> None:
    _run(_downgrade_if_v2)
