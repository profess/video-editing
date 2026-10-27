from fastapi import APIRouter, Depends, HTTPException, status
from sqlalchemy import select
from sqlalchemy.orm import Session

from app.auth import current_user
from app.config import settings
from app.db import get_db
from app.models import Task
from app.schemas import RubricItem, SampleCase, TaskDetail, TaskSummary

router = APIRouter(prefix="/api/tasks", tags=["tasks"], dependencies=[Depends(current_user)])


def task_detail(task: Task) -> TaskDetail:
    # Whitelist: hidden cases and the house bot's prompt never leave the server through this serializer.
    return TaskDetail(
        id=task.id,
        title=task.title,
        category=task.category,
        difficulty=task.difficulty,
        mode=task.mode,
        instructions=task.instructions,
        samples=[SampleCase(input=c.input, expected=c.expected) for c in task.cases if not c.is_hidden],
        hidden_case_count=sum(c.is_hidden for c in task.cases),
        rubric=[RubricItem(**r) for r in task.rubric] if task.rubric else None,
        constraints=task.constraints,
        max_prompt_chars=prompt_limit(task),
    )


def prompt_limit(task: Task) -> int:
    return task.max_prompt_chars or settings.max_prompt_chars


@router.get("", response_model=list[TaskSummary])
def list_tasks(db: Session = Depends(get_db)) -> list[TaskSummary]:
    tasks = db.scalars(select(Task).where(Task.status == "valid").order_by(Task.mode.desc(), Task.id))
    return [
        TaskSummary(id=t.id, title=t.title, category=t.category, difficulty=t.difficulty, mode=t.mode) for t in tasks
    ]


@router.get("/{task_id}", response_model=TaskDetail)
def get_task(task_id: int, db: Session = Depends(get_db)) -> TaskDetail:
    task = db.get(Task, task_id)
    if task is None or task.status != "valid":
        raise HTTPException(status.HTTP_404_NOT_FOUND, "task not found")
    return task_detail(task)
