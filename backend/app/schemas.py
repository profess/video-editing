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
    # Creative mode only.
    opponent_output: str | None = None
    verdict: str | None = None
    decided_by: str | None = None
    flag_reasons: list[str] | None = None
    judge_calls: list[JudgeCallOut] = []


class Opponent(BaseModel):
    username: str
    is_bot: bool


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
    opponent: Opponent | None
    results: list[CaseResultOut]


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
