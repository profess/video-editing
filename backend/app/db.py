import json
from collections.abc import Iterator
from datetime import UTC, datetime

from sqlalchemy import DateTime, Text, create_engine, func
from sqlalchemy.dialects import mysql
from sqlalchemy.engine import Engine
from sqlalchemy.orm import DeclarativeBase, Session, sessionmaker
from sqlalchemy.types import TypeDecorator, UserDefinedType

from app.config import settings


class UTCDateTime(TypeDecorator):
    """Timezone-aware UTC in Python, naive UTC in the database (plans/02 D12).

    MariaDB has no timezone-aware column type, and a plain DateTime(timezone=True) silently comes back naive,
    which breaks comparisons with aware datetimes (deadlines, rate-limit windows). Naive values are rejected on
    write so a missing `tz=UTC` fails loudly instead of being stored in the wrong zone.
    """

    impl = DateTime
    cache_ok = True

    def load_dialect_impl(self, dialect):
        if dialect.name == "mysql":
            return dialect.type_descriptor(mysql.DATETIME(fsp=6))
        return dialect.type_descriptor(DateTime())

    def process_bind_param(self, value: datetime | None, dialect) -> datetime | None:
        if value is None:
            return None
        if value.tzinfo is None:
            raise ValueError("naive datetime; use datetime.now(UTC)")
        return value.astimezone(UTC).replace(tzinfo=None)

    def process_result_value(self, value: datetime | None, dialect) -> datetime | None:
        return None if value is None else value.replace(tzinfo=UTC)


class _MariaVector(UserDefinedType):
    cache_ok = True

    def __init__(self, dims: int) -> None:
        self.dims = dims

    def get_col_spec(self, **kw) -> str:
        return f"VECTOR({self.dims})"

    def bind_expression(self, bindvalue):
        return func.VEC_FromText(bindvalue)

    def column_expression(self, col):
        return func.VEC_ToText(col)


class Vector(TypeDecorator):
    """An embedding (plans/06). MariaDB: native VECTOR(n), compared with VEC_DISTANCE_COSINE. Elsewhere
    (SQLite in tests): JSON text, compared in Python."""

    impl = Text
    cache_ok = True

    def __init__(self, dims: int) -> None:
        super().__init__()
        self.dims = dims

    def load_dialect_impl(self, dialect):
        if dialect.name == "mysql":
            return dialect.type_descriptor(_MariaVector(self.dims))
        return dialect.type_descriptor(Text())

    def process_bind_param(self, value: list[float] | None, dialect) -> str | None:
        return None if value is None else json.dumps([float(x) for x in value])

    def process_result_value(self, value: str | None, dialect) -> list[float] | None:
        return None if value is None else json.loads(value)


def utcnow() -> datetime:
    return datetime.now(UTC)


def make_engine(url: str, **kwargs) -> Engine:
    if url.startswith("mysql"):
        # MariaDB drops idle connections after wait_timeout; keep the session clock in UTC.
        kwargs.setdefault("pool_recycle", 1800)
        # READ COMMITTED, as on Postgres: every race in this app is settled by a conditional UPDATE or a row
        # lock, which must see the latest committed row. Under MariaDB's default REPEATABLE READ with
        # innodb_snapshot_isolation, a raced UPDATE or FOR UPDATE fails with error 1020 ("Record has changed
        # since last read") instead of matching 0 rows or waiting (found by tests/test_ratings.py).
        kwargs.setdefault("isolation_level", "READ COMMITTED")
        kwargs.setdefault("connect_args", {"init_command": "SET time_zone = '+00:00'"})
    return create_engine(url, pool_pre_ping=True, **kwargs)


engine = make_engine(settings.database_url)
SessionLocal = sessionmaker(bind=engine, expire_on_commit=False)


class Base(DeclarativeBase):
    pass


def get_db() -> Iterator[Session]:
    db = SessionLocal()
    try:
        yield db
    finally:
        db.close()


def get_session_factory() -> sessionmaker:
    """Background jobs open their own sessions; overridden in tests."""
    return SessionLocal
