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


class TaskSummary(BaseModel):
    id: int
    title: str
    category: str
    difficulty: int


class SampleCase(BaseModel):
    input: str
    expected: str


class TaskDetail(TaskSummary):
    instructions: str
    samples: list[SampleCase]
    hidden_case_count: int


class CreateMatch(BaseModel):
    task_id: int


class SubmitPrompt(BaseModel):
    prompt: str = Field(min_length=1, max_length=settings.max_prompt_chars)


class MatchCreated(BaseModel):
    id: int
    status: str


class CaseResultOut(BaseModel):
    case_number: int
    input: str
    expected: str
    output: str | None
    score: float
    error: str | None
    latency_ms: int | None


class MatchOut(BaseModel):
    id: int
    status: str
    mode: str
    executor_model: str
    task: TaskDetail
    prompt: str | None
    prompt_chars: int | None
    final_score: float | None
    results: list[CaseResultOut]
