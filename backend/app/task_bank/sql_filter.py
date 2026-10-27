"""T10 — English request → one SQLite SELECT, scored by running it on a fixture (plans/17).

Expected outputs are reference queries; the `sql_result` checker compares result rows, so any equivalent
query scores 1.
"""

from app.task_bank.spec import Case, TaskSpec

INSTRUCTIONS = """\
Each case is a request in English. Output exactly one SQLite statement of the form SELECT id FROM orders WHERE ... and nothing else. It is run against this table:

orders(id INTEGER, customer TEXT, placed_at TEXT, total REAL, status TEXT, shipped_at TEXT NULL)
- placed_at and shipped_at are dates as 'YYYY-MM-DD' text; shipped_at is NULL if the order has not shipped
- customer names are lowercase (acme, globex, initech, umbrella, hooli)
- status is one of 'paid', 'pending', 'refunded', 'cancelled'

R1 "in <month> <year>" means the whole month, first and last day included.
R2 "shipped" means shipped_at IS NOT NULL; "not shipped" means shipped_at IS NULL.
R3 "over" and "under" are strict (> and <); "at least" is >=.
R4 For differences between dates use julianday().
R5 Only add ORDER BY when the request asks for an order.

Scoring runs your query and compares the returned ids to the right answer, so any correct query works. Code fences, explanations, or more than one statement score zero.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = Case("Orders from customer initech", "SELECT id FROM orders WHERE customer = 'initech'")

HIDDEN = [
    Case(
        "Orders placed in March 2026 that have not shipped",
        "SELECT id FROM orders WHERE placed_at BETWEEN '2026-03-01' AND '2026-03-31' AND shipped_at IS NULL",
        "R1,R2",
    ),
    Case(
        "Orders over $50 placed in March 2026",
        "SELECT id FROM orders WHERE total > 50 AND placed_at BETWEEN '2026-03-01' AND '2026-03-31'",
        "R1,R3",
    ),
    Case(
        "Paid orders of at least $50",
        "SELECT id FROM orders WHERE total >= 50 AND status = 'paid'",
        "R3",
    ),
    Case(
        "Orders that are not paid or were placed before 2026",
        "SELECT id FROM orders WHERE status != 'paid' OR placed_at < '2026-01-01'",
        "",
    ),
    Case(
        "Orders that are neither refunded nor cancelled and have shipped",
        "SELECT id FROM orders WHERE status NOT IN ('refunded', 'cancelled') AND shipped_at IS NOT NULL",
        "R2",
    ),
    Case(
        "Orders shipped on the same day they were placed",
        "SELECT id FROM orders WHERE shipped_at = placed_at",
        "R2",
    ),
    Case(
        "Acme's orders, most expensive first",
        "SELECT id FROM orders WHERE customer = 'acme' ORDER BY total DESC",
        "R5",
    ),
    Case(
        "Orders placed in the first quarter of 2026 by globex or hooli",
        "SELECT id FROM orders WHERE placed_at BETWEEN '2026-01-01' AND '2026-03-31' "
        "AND customer IN ('globex', 'hooli')",
        "R1",
    ),
    Case(
        "Orders that took more than 1 day to ship",
        "SELECT id FROM orders WHERE julianday(shipped_at) - julianday(placed_at) > 1",
        "R2,R3,R4",
    ),
    Case(
        "Pending orders and orders under $20",
        "SELECT id FROM orders WHERE status = 'pending' OR total < 20",
        "R3",
    ),
]

VALIDATION = [
    Case(
        "Orders placed in February 2026 that shipped",
        "SELECT id FROM orders WHERE placed_at BETWEEN '2026-02-01' AND '2026-02-28' AND shipped_at IS NOT NULL",
        "R1,R2",
    ),
    Case(
        "Orders over $100 that are not refunded",
        "SELECT id FROM orders WHERE total > 100 AND status != 'refunded'",
        "R3",
    ),
    Case(
        "Cancelled orders or orders placed on 2026-03-31",
        "SELECT id FROM orders WHERE status = 'cancelled' OR placed_at = '2026-03-31'",
        "",
    ),
    Case(
        "Unshipped orders, oldest first",
        "SELECT id FROM orders WHERE shipped_at IS NULL ORDER BY placed_at",
        "R2,R5",
    ),
    Case("Orders placed in April 2026 or later", "SELECT id FROM orders WHERE placed_at >= '2026-04-01'", ""),
]

BRONZE = "Write a SQLite query SELECT id FROM orders WHERE ... for the request."

SILVER = "Write ONE SQLite query SELECT id FROM orders WHERE ... for the request. Table orders(id, customer, placed_at, total, status, shipped_at). Output only the SQL, no code fences."

GOLD = "One line of SQL only, no fences: SELECT id FROM orders WHERE ... Table orders(id, customer lowercase, placed_at 'YYYY-MM-DD', total, status 'paid'|'pending'|'refunded'|'cancelled', shipped_at NULL = not shipped). A month = BETWEEN first AND last day. over >, under <, at least >=. Day diff: julianday(). ORDER BY only if asked."

TASK = TaskSpec(
    slug="sql-filter",
    title="English → SQL filter",
    category="transformation",
    difficulty=4,
    checker="sql_result",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
)
