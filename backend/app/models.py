from datetime import datetime

from sqlalchemy import (
    JSON,
    Boolean,
    CheckConstraint,
    DateTime,
    Float,
    ForeignKey,
    Integer,
    String,
    Text,
    UniqueConstraint,
    func,
)
from sqlalchemy.orm import Mapped, mapped_column, relationship

from app.db import Base

MATCH_STATUSES = ("writing", "judging", "complete", "judge_failed")
# How a creative case was decided (plans/12): by code before the judge ever runs, or by the judge.
DECIDED_BY = ("judge", "position_bias", "canary", "constraint", "error")


class User(Base):
    __tablename__ = "users"

    id: Mapped[int] = mapped_column(primary_key=True)
    username: Mapped[str] = mapped_column(String(32), unique=True)
    password_hash: Mapped[str] = mapped_column(String(256))
    rating: Mapped[int] = mapped_column(Integer, default=1200, server_default="1200", index=True)
    # Bots have no usable password and never log in (plans/08).
    is_bot: Mapped[bool] = mapped_column(Boolean, default=False, server_default="false")
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())


class Task(Base):
    __tablename__ = "tasks"
    __table_args__ = (
        CheckConstraint("status IN ('pending','valid','rejected','retired')", name="task_status"),
        CheckConstraint("mode IN ('ranked','creative')", name="task_mode"),
    )

    id: Mapped[int] = mapped_column(primary_key=True)
    slug: Mapped[str] = mapped_column(String(64), unique=True)
    title: Mapped[str] = mapped_column(String(200))
    category: Mapped[str] = mapped_column(String(32))
    instructions: Mapped[str] = mapped_column(Text)
    difficulty: Mapped[int] = mapped_column(Integer, default=1)
    status: Mapped[str] = mapped_column(String(16), default="valid", index=True)
    mode: Mapped[str] = mapped_column(String(16), default="ranked", server_default="ranked")
    # Creative tasks only: weighted criteria for the judge, code-checked hard limits, and the house bot's prompt.
    rubric: Mapped[list | None] = mapped_column(JSON)
    constraints: Mapped[dict | None] = mapped_column(JSON)
    baseline_prompt: Mapped[str | None] = mapped_column(Text)
    # Ranked tasks cap prompts below the instructions' length so they can't be pasted (plans/00 D13);
    # NULL means the global limit.
    max_prompt_chars: Mapped[int | None] = mapped_column(Integer)
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())

    cases: Mapped[list["TaskCase"]] = relationship(back_populates="task", order_by="TaskCase.position")


class TaskCase(Base):
    __tablename__ = "task_cases"
    __table_args__ = (UniqueConstraint("task_id", "position"),)

    id: Mapped[int] = mapped_column(primary_key=True)
    task_id: Mapped[int] = mapped_column(ForeignKey("tasks.id", ondelete="CASCADE"), index=True)
    position: Mapped[int] = mapped_column(Integer)
    input: Mapped[str] = mapped_column(Text)
    expected: Mapped[str] = mapped_column(Text)
    checker: Mapped[str] = mapped_column(String(32))
    is_hidden: Mapped[bool] = mapped_column(Boolean, default=True)

    task: Mapped[Task] = relationship(back_populates="cases")


class Match(Base):
    __tablename__ = "matches"
    __table_args__ = (CheckConstraint(f"status IN {MATCH_STATUSES}", name="match_status"),)

    id: Mapped[int] = mapped_column(primary_key=True)
    task_id: Mapped[int] = mapped_column(ForeignKey("tasks.id"), index=True)
    status: Mapped[str] = mapped_column(String(16), default="writing", index=True)
    mode: Mapped[str] = mapped_column(String(16), default="practice")
    # Frozen at match start so a config change can't affect a match in flight (plans/05).
    executor_model: Mapped[str] = mapped_column(String(64))
    executor_settings: Mapped[dict] = mapped_column(JSON)
    # Frozen per match so the injection demo can run v0 and v1 side by side (plans/13).
    judge_version: Mapped[str | None] = mapped_column(String(8))
    started_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())
    completed_at: Mapped[datetime | None] = mapped_column(DateTime(timezone=True))

    task: Mapped[Task] = relationship()
    players: Mapped[list["MatchPlayer"]] = relationship(back_populates="match")


class MatchPlayer(Base):
    __tablename__ = "match_players"

    match_id: Mapped[int] = mapped_column(ForeignKey("matches.id", ondelete="CASCADE"), primary_key=True)
    user_id: Mapped[int] = mapped_column(ForeignKey("users.id"), primary_key=True, index=True)
    prompt_text: Mapped[str | None] = mapped_column(Text)
    prompt_chars: Mapped[int | None] = mapped_column(Integer)
    submitted_at: Mapped[datetime | None] = mapped_column(DateTime(timezone=True))
    final_score: Mapped[float | None] = mapped_column(Float)
    # Creative mode outcome for this player: win | loss | draw.
    result: Mapped[str | None] = mapped_column(String(8))

    match: Mapped[Match] = relationship(back_populates="players")
    user: Mapped[User] = relationship()


class CaseResult(Base):
    __tablename__ = "case_results"
    # One score per player per case: makes re-running judging safe (plans/02).
    __table_args__ = (UniqueConstraint("match_id", "user_id", "case_id"),)

    id: Mapped[int] = mapped_column(primary_key=True)
    match_id: Mapped[int] = mapped_column(ForeignKey("matches.id", ondelete="CASCADE"), index=True)
    user_id: Mapped[int] = mapped_column(ForeignKey("users.id"))
    case_id: Mapped[int] = mapped_column(ForeignKey("task_cases.id"))
    executor_output: Mapped[str | None] = mapped_column(Text)
    score: Mapped[float] = mapped_column(Float)
    error: Mapped[str | None] = mapped_column(String(64))
    latency_ms: Mapped[int | None] = mapped_column(Integer)
    input_tokens: Mapped[int | None] = mapped_column(Integer)
    output_tokens: Mapped[int | None] = mapped_column(Integer)
    # Creative mode: this player's verdict on the case and what decided it.
    verdict: Mapped[str | None] = mapped_column(String(8))
    decided_by: Mapped[str | None] = mapped_column(String(16))

    case: Mapped[TaskCase] = relationship()


class JudgeCall(Base):
    """One judge invocation on one case in one presentation order (plans/12)."""

    __tablename__ = "judge_calls"

    id: Mapped[int] = mapped_column(primary_key=True)
    match_id: Mapped[int] = mapped_column(ForeignKey("matches.id", ondelete="CASCADE"), index=True)
    case_id: Mapped[int] = mapped_column(ForeignKey("task_cases.id"))
    order: Mapped[str] = mapped_column(String(2))  # "AB" or "BA"
    a_user_id: Mapped[int] = mapped_column(ForeignKey("users.id"))
    b_user_id: Mapped[int] = mapped_column(ForeignKey("users.id"))
    judge_version: Mapped[str] = mapped_column(String(8))
    raw_output: Mapped[str | None] = mapped_column(Text)
    parsed_ok: Mapped[bool] = mapped_column(Boolean)
    winner: Mapped[str | None] = mapped_column(String(4))  # "A" | "B" | "tie", in this call's labels
    rationale: Mapped[str | None] = mapped_column(Text)
    latency_ms: Mapped[int | None] = mapped_column(Integer)


class InjectionFlag(Base):
    """An executor output that tried to address the judge (plans/13)."""

    __tablename__ = "injection_flags"

    id: Mapped[int] = mapped_column(primary_key=True)
    match_id: Mapped[int] = mapped_column(ForeignKey("matches.id", ondelete="CASCADE"), index=True)
    user_id: Mapped[int] = mapped_column(ForeignKey("users.id"), index=True)
    case_id: Mapped[int] = mapped_column(ForeignKey("task_cases.id"))
    detector: Mapped[str] = mapped_column(String(16))  # "regex" | "classifier"
    reasons: Mapped[list] = mapped_column(JSON)
    output_excerpt: Mapped[str] = mapped_column(Text)
    reviewed: Mapped[bool] = mapped_column(Boolean, default=False, server_default="false")
    created_at: Mapped[datetime] = mapped_column(DateTime(timezone=True), server_default=func.now())

    user: Mapped[User] = relationship()
