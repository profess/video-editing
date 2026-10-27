from datetime import datetime

from sqlalchemy import (
    JSON,
    Boolean,
    CheckConstraint,
    Double,
    ForeignKey,
    Integer,
    String,
    Text,
    UniqueConstraint,
    false,
)
from sqlalchemy.orm import Mapped, mapped_column, relationship

from app.config import settings
from app.db import Base, UTCDateTime, Vector, utcnow

MATCH_STATUSES = ("writing", "judging", "complete", "judge_failed", "forfeit", "void")
# How a creative case was decided (plans/12): by code before the judge ever runs, or by the judge.
DECIDED_BY = ("judge", "position_bias", "canary", "constraint", "error")


class User(Base):
    __tablename__ = "users"

    id: Mapped[int] = mapped_column(primary_key=True)
    username: Mapped[str] = mapped_column(String(32), unique=True)
    password_hash: Mapped[str] = mapped_column(String(256))
    rating: Mapped[int] = mapped_column(Integer, default=1200, server_default="1200", index=True)
    # Rated games only; K is larger for the first few (plans/09).
    games_played: Mapped[int] = mapped_column(Integer, default=0, server_default="0")
    # Bots have no usable password and never log in (plans/08).
    is_bot: Mapped[bool] = mapped_column(Boolean, default=False, server_default=false())
    # Ranked bots only: "bronze" | "silver" | "gold" (plans/08). NULL for humans and the creative house bot.
    bot_level: Mapped[str | None] = mapped_column(String(8))
    created_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)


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
    # Provenance (plans/06): handwritten (plans/17) or produced by the generation agent.
    source: Mapped[str] = mapped_column(String(16), default="handwritten", server_default="handwritten")
    generation_run_id: Mapped[int | None] = mapped_column(Integer, index=True)
    reject_reason: Mapped[str | None] = mapped_column(Text)
    # The agent's Python answer key. Server-only: never serialized (task_detail whitelists fields).
    reference_solution: Mapped[str | None] = mapped_column(Text)
    embedding: Mapped[list[float] | None] = mapped_column(Vector(settings.llm_embed_dims))
    created_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)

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
    started_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)
    # Server-side writing deadline (plans/07); NULL for untimed practice and creative matches.
    deadline: Mapped[datetime | None] = mapped_column(UTCDateTime)
    # Set when judging starts, so a judge task that died (e.g. a restart) can be found and re-run.
    judging_started_at: Mapped[datetime | None] = mapped_column(UTCDateTime)
    completed_at: Mapped[datetime | None] = mapped_column(UTCDateTime)
    # Scored two-player matches: what settled it — "accuracy", "length" (5% tiebreak), or "draw" (plans/05).
    decided_by: Mapped[str | None] = mapped_column(String(16))
    # Set (conditionally, exactly once) when Elo is applied for a ranked match (plans/09).
    rated_at: Mapped[datetime | None] = mapped_column(UTCDateTime)

    task: Mapped[Task] = relationship()
    players: Mapped[list["MatchPlayer"]] = relationship(back_populates="match")


class MatchPlayer(Base):
    __tablename__ = "match_players"

    match_id: Mapped[int] = mapped_column(ForeignKey("matches.id", ondelete="CASCADE"), primary_key=True)
    user_id: Mapped[int] = mapped_column(ForeignKey("users.id"), primary_key=True, index=True)
    prompt_text: Mapped[str | None] = mapped_column(Text)
    prompt_chars: Mapped[int | None] = mapped_column(Integer)
    # prompt_text with submitted_at NULL is a saved draft; the deadline sweeper auto-submits it (plans/07).
    submitted_at: Mapped[datetime | None] = mapped_column(UTCDateTime)
    auto_submitted: Mapped[bool] = mapped_column(Boolean, default=False, server_default=false())
    # Ranked: the rating before this match and the change applied (plans/09).
    rating_before: Mapped[int | None] = mapped_column(Integer)
    elo_delta: Mapped[int | None] = mapped_column(Integer)
    # Bots only: when the bot "finishes typing" and submits (plans/08).
    bot_finish_at: Mapped[datetime | None] = mapped_column(UTCDateTime)
    final_score: Mapped[float | None] = mapped_column(Double)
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
    score: Mapped[float] = mapped_column(Double)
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
    reviewed: Mapped[bool] = mapped_column(Boolean, default=False, server_default=false())
    created_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)

    user: Mapped[User] = relationship()


class BotPrompt(Base):
    """A ranked bot's prompt for one task (plans/08, plans/17). Never sent to clients before a match ends."""

    __tablename__ = "bot_prompts"
    __table_args__ = (UniqueConstraint("task_id", "bot_user_id"),)

    id: Mapped[int] = mapped_column(primary_key=True)
    task_id: Mapped[int] = mapped_column(ForeignKey("tasks.id", ondelete="CASCADE"), index=True)
    bot_user_id: Mapped[int] = mapped_column(ForeignKey("users.id"))
    prompt_text: Mapped[str] = mapped_column(Text)
    source: Mapped[str] = mapped_column(String(16), default="handwritten")  # "handwritten" | "generated"


class QueueEntry(Base):
    """A player waiting for a ranked match (plans/08). One row per user; deleted when matched."""

    __tablename__ = "queue_entries"

    id: Mapped[int] = mapped_column(primary_key=True)
    user_id: Mapped[int] = mapped_column(ForeignKey("users.id"), unique=True)
    rating_at_join: Mapped[int] = mapped_column(Integer, index=True)
    joined_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow, index=True)
    # Refreshed by every GET /api/queue; entries not polled for a while belong to closed tabs and are dropped.
    last_seen_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)


class RatingHistory(Base):
    """One rating change per user per ranked match; the UNIQUE constraint makes applying it idempotent (plans/09)."""

    __tablename__ = "rating_history"
    __table_args__ = (UniqueConstraint("user_id", "match_id"),)

    id: Mapped[int] = mapped_column(primary_key=True)
    user_id: Mapped[int] = mapped_column(ForeignKey("users.id"), index=True)
    match_id: Mapped[int] = mapped_column(ForeignKey("matches.id"))
    old_rating: Mapped[int] = mapped_column(Integer)
    new_rating: Mapped[int] = mapped_column(Integer)
    k_factor: Mapped[int] = mapped_column(Integer)
    created_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)


class LLMCall(Base):
    """One LLM request (plans/04): latency, tokens, and errors per role, for stats and evaluation (plans/14)."""

    __tablename__ = "llm_calls"

    id: Mapped[int] = mapped_column(primary_key=True)
    role: Mapped[str] = mapped_column(String(16), index=True)
    model: Mapped[str] = mapped_column(String(64))
    match_id: Mapped[int | None] = mapped_column(Integer, index=True)
    generation_run_id: Mapped[int | None] = mapped_column(Integer, index=True)
    latency_ms: Mapped[int] = mapped_column(Integer)
    input_tokens: Mapped[int | None] = mapped_column(Integer)
    output_tokens: Mapped[int | None] = mapped_column(Integer)
    error: Mapped[str | None] = mapped_column(String(64))
    created_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow, index=True)


class GenerationRun(Base):
    """One run of the task-generation agent, accepted or not (plans/06). Rejects are kept with their reason so the
    acceptance rate and failure modes can be reported (plans/14)."""

    __tablename__ = "generation_runs"
    __table_args__ = (
        CheckConstraint("outcome IN ('running','accepted','rejected','error')", name="generation_outcome"),
    )

    id: Mapped[int] = mapped_column(primary_key=True)
    model: Mapped[str] = mapped_column(String(64))
    prompt_version: Mapped[str] = mapped_column(String(16))
    started_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)
    finished_at: Mapped[datetime | None] = mapped_column(UTCDateTime)
    outcome: Mapped[str] = mapped_column(String(16), default="running")
    reason: Mapped[str | None] = mapped_column(Text)
    task_id: Mapped[int | None] = mapped_column(ForeignKey("tasks.id"))
    tool_calls: Mapped[int] = mapped_column(Integer, default=0)
    details: Mapped[dict] = mapped_column(JSON, default=dict)


class EvalLabel(Base):
    """A blind human judgment of which side did better (plans/14 E5 ranked prompts, E6 creative outputs).

    Labelers see sides A and B in random order and never the system's verdict; `a_user_id` records which player
    was shown as A so the label can be compared with the system afterwards.
    """

    __tablename__ = "eval_labels"
    __table_args__ = (
        UniqueConstraint("labeler_id", "kind", "match_id", "case_id"),
        CheckConstraint("kind IN ('ranked','creative')", name="eval_label_kind"),
        CheckConstraint("winner IN ('A','B','tie')", name="eval_label_winner"),
    )

    id: Mapped[int] = mapped_column(primary_key=True)
    labeler_id: Mapped[int] = mapped_column(ForeignKey("users.id"))
    kind: Mapped[str] = mapped_column(String(16))
    match_id: Mapped[int] = mapped_column(ForeignKey("matches.id"), index=True)
    # Creative labels are per case; ranked labels judge the whole prompt (case_id 0).
    case_id: Mapped[int] = mapped_column(Integer, default=0)
    a_user_id: Mapped[int] = mapped_column(ForeignKey("users.id"))
    b_user_id: Mapped[int] = mapped_column(ForeignKey("users.id"))
    winner: Mapped[str] = mapped_column(String(4))
    created_at: Mapped[datetime] = mapped_column(UTCDateTime, default=utcnow)
