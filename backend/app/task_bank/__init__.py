"""Handwritten ranked task bank (plans/17). Order here is the order tasks are listed in the UI."""

from app.task_bank import address, dates, invoice, logs, prices, redact, sentiment, shopping, sql_filter, triage
from app.task_bank.spec import Case, TaskSpec

TASKS: list[TaskSpec] = [
    invoice.TASK,
    triage.TASK,
    address.TASK,
    redact.TASK,
    sentiment.TASK,
    shopping.TASK,
    logs.TASK,
    dates.TASK,
    prices.TASK,
    sql_filter.TASK,
]

__all__ = ["TASKS", "Case", "TaskSpec"]
