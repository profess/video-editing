"""Idempotent seed of the handwritten M2 task (plans/01). Run: python -m app.seed"""

import json

from sqlalchemy import select
from sqlalchemy.orm import Session

from app.db import SessionLocal
from app.models import Task, TaskCase

INVOICE_INSTRUCTIONS = (
    "You will be given the text of an invoice, receipt, or billing statement. "
    "Your prompt must make the model output ONLY a JSON object of the form "
    '{"date": "YYYY-MM-DD", "total": <number>}.\n\n'
    "- date: the date the document was issued (not an order date or a due date).\n"
    "- total: the final amount the customer owes, after any taxes, fees, and discounts, "
    "as a JSON number with no currency symbol or thousands separator.\n\n"
    "Scoring is strict: anything other than the bare JSON object (code fences, prose, extra keys) scores zero."
)


def _expected(date: str, total: float) -> str:
    return json.dumps({"date": date, "total": total})


# (input, expected, is_hidden). Hidden cases are edge cases a lazy prompt should miss (plans/00 D3).
INVOICE_CASES = [
    (
        "ACME Office Supplies\nInvoice #1043\nDate: 01/15/2026\nPrinter paper x2 @ $10.00\nTotal: $20.00",
        _expected("2026-01-15", 20.0),
        False,
    ),
    (
        "Blue Lantern Cafe\nRECEIPT\n03/14/2026 12:41 PM\n2x Latte 9.50\n1x Croissant 3.25\nTOTAL $12.75\nThank you!",
        _expected("2026-03-14", 12.75),
        True,
    ),
    (
        "Müller Bürobedarf GmbH\nRechnung Nr. 2026-0117\nRechnungsdatum: 14.03.2026\n"
        "Nettobetrag: 1.037,39 €\nMwSt 19%: 197,11 €\nGesamtbetrag: 1.234,50 €",
        _expected("2026-03-14", 1234.5),
        True,
    ),
    (
        "Northwind Hardware\nInvoice INV-5521\nInvoice Date: 2026-02-03\nSubtotal: $480.00\n"
        "Sales Tax (6%): $28.80\nShipping: $15.00\nTotal: $523.80",
        _expected("2026-02-03", 523.8),
        True,
    ),
    (
        "Greenfield Landscaping\nInvoice Date: April 2, 2026\nLawn service (April): $350.00\nTotal: $350.00\n"
        "Loyalty discount (10%): -$35.00\nAmount Due: $315.00",
        _expected("2026-04-02", 315.0),
        True,
    ),
    (
        "Harbor Dental Group\nStatement issued March 3rd, 2026\nCleaning ............ 120.00\n"
        "X-ray ............... 85.00\nBalance due: USD 205.00",
        _expected("2026-03-03", 205.0),
        True,
    ),
    (
        "Orion Electronics\nOrder Date: 02/01/2026\nInvoice Date: 02/09/2026\nDue Date: 03/11/2026\n"
        "Laptop stand 1 x 49.99\nUSB-C hub 1 x 34.99\nTotal Due: $84.98",
        _expected("2026-02-09", 84.98),
        True,
    ),
]


def seed(db: Session) -> None:
    if db.scalar(select(Task).where(Task.slug == "invoice-json")):
        return
    task = Task(
        slug="invoice-json",
        title="Invoice → JSON",
        category="extraction",
        instructions=INVOICE_INSTRUCTIONS,
        difficulty=2,
        status="valid",
    )
    db.add(task)
    db.flush()
    for position, (case_input, expected, hidden) in enumerate(INVOICE_CASES):
        db.add(
            TaskCase(
                task_id=task.id,
                position=position,
                input=case_input,
                expected=expected,
                checker="json_equal",
                is_hidden=hidden,
            )
        )
    db.commit()


if __name__ == "__main__":
    with SessionLocal() as session:
        seed(session)
    print("seed complete")
