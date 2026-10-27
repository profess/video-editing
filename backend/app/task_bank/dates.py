"""T8 — resolve relative date phrases under stated conventions (plans/17).

Expected answers are computed by `resolve`, the executable version of the conventions in the instructions.
"""

import calendar
import re
from datetime import date, timedelta

from app.task_bank.spec import Case, TaskSpec

WEEKDAYS = ["monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"]


def _add_months(d: date, n: int) -> date:
    y, m = divmod(d.month - 1 + n, 12)
    year, month = d.year + y, m + 1
    return date(year, month, min(d.day, calendar.monthrange(year, month)[1]))


def resolve(ref: date, phrase: str) -> date:
    p = phrase.lower().strip()
    if m := re.fullmatch(r"next (\w+)", p):
        wd = WEEKDAYS.index(m.group(1))
        return ref + timedelta(days=(wd - ref.weekday() - 1) % 7 + 1)
    if m := re.fullmatch(r"(\w+) next week", p):
        monday = ref - timedelta(days=ref.weekday()) + timedelta(days=7)
        return monday + timedelta(days=WEEKDAYS.index(m.group(1)))
    if m := re.fullmatch(r"the (\w+) after next", p):
        monday = ref - timedelta(days=ref.weekday()) + timedelta(days=14)
        return monday + timedelta(days=WEEKDAYS.index(m.group(1)))
    if p == "the end of next quarter":
        start = date(ref.year, 3 * ((ref.month - 1) // 3) + 1, 1)
        nxt = _add_months(start, 3)
        last = _add_months(nxt, 2)
        return last.replace(day=calendar.monthrange(last.year, last.month)[1])
    if m := re.fullmatch(r"in (\d+) days?", p):
        return ref + timedelta(days=int(m.group(1)))
    if m := re.fullmatch(r"in (\d+) weeks?", p):
        return ref + timedelta(weeks=int(m.group(1)))
    if m := re.fullmatch(r"in (\d+) months?", p):
        return _add_months(ref, int(m.group(1)))
    if m := re.fullmatch(r"(\d+) business days? later", p):
        d, left = ref, int(m.group(1))
        while left:
            d += timedelta(days=1)
            left -= d.weekday() < 5
        return d
    if p == "the last business day of next month":
        first = _add_months(ref.replace(day=1), 1)
        d = first.replace(day=calendar.monthrange(first.year, first.month)[1])
        while d.weekday() >= 5:
            d -= timedelta(days=1)
        return d
    if m := re.fullmatch(r"the (first|second|third) (\w+) of next month", p):
        d = _add_months(ref.replace(day=1), 1)
        first = d + timedelta(days=(WEEKDAYS.index(m.group(2)) - d.weekday()) % 7)
        return first + timedelta(weeks=["first", "second", "third"].index(m.group(1)))
    raise ValueError(phrase)


def _case(ref: str, phrase: str, rule: str = "") -> Case:
    r = date.fromisoformat(ref)
    text = f"Reference date: {ref} ({WEEKDAYS[r.weekday()].capitalize()})\nPhrase: {phrase}"
    return Case(text, resolve(r, phrase).isoformat(), rule)


INSTRUCTIONS = """\
Each case gives a reference date (with its weekday) and a relative date phrase. The model may reason first, but its output must end with a final line of the form:
ANSWER: YYYY-MM-DD
Only the last ANSWER line is scored.

Conventions:
R1 "next <weekday>" is the first such day strictly after the reference date.
R2 "<weekday> next week" is that weekday in the calendar week after the reference date's week. Weeks run Monday to Sunday.
R3 "in N days / weeks" adds N days (or 7N).
R4 "in N months" keeps the day of the month, or the month's last day if it does not exist (Jan 31 + 1 month = Feb 28).
R5 Business days are Mon-Fri (no holidays); "N business days later" counts N of them after the reference date.
R6 "the last business day of next month" and "the first/second <weekday> of next month" refer to the calendar month after the reference date's month.
R7 "the <weekday> after next" is that weekday in the week after next week.
R8 Quarters are Jan-Mar, Apr-Jun, Jul-Sep, Oct-Dec. "the end of next quarter" is the last day of the quarter after the reference date's quarter.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = _case("2026-03-10", "in 10 days")

HIDDEN = [
    _case("2026-03-16", "the Friday after next", "R7"),
    _case("2026-03-18", "next Wednesday", "R1"),
    _case("2026-03-16", "Tuesday next week", "R2"),
    _case("2026-01-31", "in 1 month", "R4"),
    _case("2026-03-27", "3 business days later", "R5"),
    _case("2026-04-10", "the last business day of next month", "R5,R6"),
    _case("2026-02-20", "the first Monday of next month", "R6"),
    _case("2026-03-14", "the end of next quarter", "R8"),
    _case("2026-04-22", "the second Tuesday of next month", "R6"),
    _case("2026-03-14", "next Saturday", "R1"),
]

VALIDATION = [
    _case("2026-11-04", "the end of next quarter", "R8"),
    _case("2026-05-13", "Friday next week", "R2"),
    _case("2026-10-31", "in 1 month", "R4"),
    _case("2026-07-01", "the Monday after next", "R7"),
    _case("2026-09-10", "the last business day of next month", "R5,R6"),
]

BRONZE = "Resolve the date phrase relative to the reference date. End with ANSWER: YYYY-MM-DD"

SILVER = "Resolve the relative date phrase from the reference date. Reason briefly, then end with ANSWER: YYYY-MM-DD."

GOLD = 'Reason in short steps naming each weekday, then end with ANSWER: YYYY-MM-DD. "next X": first X strictly after ref. Weeks are Mon-Sun: "X next week" = X in the following week, "X after next" = X two weeks on. Quarters end Mar/Jun/Sep/Dec 31/30. Months clamp to month end. Business days Mon-Fri, count one by one.'

TASK = TaskSpec(
    slug="relative-dates",
    title="Resolve relative dates",
    category="reasoning",
    difficulty=5,
    checker="final_answer",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
    status="rejected",
    reject_reason="Even a one-line prompt scores 0.90 and runs vary by 0.20: the model reasons about calendars well by default (gate 2026-10-27).",
)
