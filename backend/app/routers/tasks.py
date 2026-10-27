from fastapi import APIRouter, Depends, HTTPException, status
from sqlalchemy import select
from sqlalchemy.orm import Session

from app.auth import current_user
from app.db import get_db
from app.models import Task
from app.schemas import SampleCase, TaskDetail, TaskSummary

router = APIRouter(prefix="/api/tasks", tags=["tasks"], dependencies=[Depends(current_user)])


def task_detail(task: Task) -> TaskDetail:
    # Whitelist: hidden cases never leave the server through this serializer.
    return TaskDetail(
        id=task.id,
        title=task.title,
        category=task.category,
        difficulty=task.difficulty,
        instructions=task.instructions,
        samples=[SampleCase(input=c.input, expected=c.expected) for c in task.cases if not c.is_hidden],
        hidden_case_count=sum(c.is_hidden for c in task.cases),
    )


@router.get("", response_model=list[TaskSummary])
def list_tasks(db: Session = Depends(get_db)) -> list[TaskSummary]:
    tasks = db.scalars(select(Task).where(Task.status == "valid").order_by(Task.id))
    return [TaskSummary(id=t.id, title=t.title, category=t.category, difficulty=t.difficulty) for t in tasks]


@router.get("/{task_id}", response_model=TaskDetail)
def get_task(task_id: int, db: Session = Depends(get_db)) -> TaskDetail:
    task = db.get(Task, task_id)
    if task is None or task.status != "valid":
        raise HTTPException(status.HTTP_404_NOT_FOUND, "task not found")
    return task_detail(task)
