from datetime import datetime
from typing import Literal

from pydantic import BaseModel, Field

from app.config import settings


class Credentials(BaseModel):
    username: str = Field(min_length=3, max_length=32, pattern=r"^[A-Za-z0-9_]+$")
    password: str = Field(min_length=8, max_length=128)


class TokenOut(BaseModel):
    token: str
    username: str


class UserOut(BaseModel):
    id: int
    username: str
    rating: int
    is_admin: bool


class TaskSummary(BaseModel):
    id: int
    title: str
    category: str
    difficulty: int
    mode: str


class SampleCase(BaseModel):
    input: str
    expected: str


class RubricItem(BaseModel):
    criterion: str
    weight: int


class TaskDetail(TaskSummary):
    instructions: str
    samples: list[SampleCase]
    hidden_case_count: int
    rubric: list[RubricItem] | None = None
    constraints: dict | None = None
    max_prompt_chars: int


class CreateMatch(BaseModel):
    task_id: int
    # Admin-only override for the prompt-injection before/after demo (plans/13).
    judge_version: Literal["v0", "v1"] | None = None


class DraftPrompt(BaseModel):
    # May be empty (the player cleared it); the per-task budget is checked in the route.
    prompt: str = Field(max_length=settings.max_prompt_chars)


class SubmitPrompt(BaseModel):
    prompt: str = Field(min_length=1, max_length=settings.max_prompt_chars)


class MatchCreated(BaseModel):
    id: int
    status: str


class JudgeCallOut(BaseModel):
    order: str
    # Which label ("A"/"B") your output had in this call, and the verdict translated to you.
    your_label: str
    verdict: Literal["win", "loss", "tie"]
    parsed_ok: bool
    rationale: str | None


class CaseResultOut(BaseModel):
    case_number: int
    input: str
    expected: str
    output: str | None
    score: float
    error: str | None
    latency_ms: int | None
    # The opponent's result on the same case, after the match (their prompt is never shown before then).
    opponent_score: float | None = None
    # Creative mode only.
    opponent_output: str | None = None
    verdict: str | None = None
    decided_by: str | None = None
    flag_reasons: list[str] | None = None
    judge_calls: list[JudgeCallOut] = []


class Opponent(BaseModel):
    username: str
    is_bot: bool
    rating: int | None = None


class MatchOut(BaseModel):
    id: int
    status: str
    mode: str
    executor_model: str
    judge_version: str | None
    task: TaskDetail
    prompt: str | None
    prompt_chars: int | None
    final_score: float | None
    result: str | None
    opponent_score: float | None = None
    # The opponent's prompt, only once the match is over (plans/03: replays; plans/13 T5: never before).
    opponent_prompt: str | None = None
    # Ranked: the rating change applied for this match and the rating after it (plans/09).
    elo_delta: int | None = None
    new_rating: int | None = None
    # Scored two-player matches: "accuracy", "length" (shorter prompt by ≥ 5%), or "draw" (plans/05).
    decided_by: str | None = None
    opponent: Opponent | None
    results: list[CaseResultOut]
    # Lifecycle (plans/07). The client counts down from deadline − server_time, never its own clock.
    deadline: datetime | None = None
    server_time: datetime
    submitted: bool
    auto_submitted: bool = False
    opponent_submitted: bool | None = None


class LeaderboardRow(BaseModel):
    rank: int
    username: str
    rating: int
    games_played: int
    wins: int
    draws: int
    losses: int


class BotLine(BaseModel):
    username: str
    rating: int
    level: str | None


class LeaderboardOut(BaseModel):
    players: list[LeaderboardRow]
    bots: list[BotLine]
    next_cursor: int | None
    min_games: int


class RatingPoint(BaseModel):
    match_id: int
    rating: int
    at: datetime


class MatchSummary(BaseModel):
    id: int
    mode: str
    status: str
    task_title: str
    started_at: datetime
    result: str | None
    final_score: float | None
    elo_delta: int | None
    opponent: str | None
    opponent_is_bot: bool | None


class Profile(BaseModel):
    username: str
    rating: int
    games_played: int
    is_bot: bool
    rank: int | None
    wins: int
    draws: int
    losses: int
    history: list[RatingPoint]
    recent: list[MatchSummary]


class QueueStatus(BaseModel):
    queued: bool
    waited_s: float | None = None
    window: int | None = None  # current ± rating window
    bot_in_s: float | None = None  # seconds until a bot is offered
    match_id: int | None = None  # set once the matchmaker has paired you


class InjectionFlagOut(BaseModel):
    id: int
    match_id: int
    username: str
    task_title: str
    case_input: str
    detector: str
    reasons: list[str]
    output_excerpt: str
    reviewed: bool
    created_at: datetime
