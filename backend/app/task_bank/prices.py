"""T9 — compare two offers by unit price: unit conversion, multi-buy deals, shipping (plans/17).

Each offer is structured data rendered to text; `cheaper` computes the answer key from the same data.
"""

from dataclasses import dataclass

from app.task_bank.spec import Case, TaskSpec

GRAMS = {"g": 1.0, "kg": 1000.0, "lb": 453.6, "oz": 28.35, "ml": 1.0, "L": 1000.0}


@dataclass(frozen=True)
class Offer:
    text: str
    paid: float  # total money paid, including shipping
    amount: float  # grams, ml, or items received


def per_unit(o: Offer) -> float:
    return o.paid / o.amount


def cheaper(a: Offer, b: Offer) -> str:
    pa, pb = per_unit(a), per_unit(b)
    if abs(pa - pb) / min(pa, pb) <= 0.01:
        return "equal"
    return "A" if pa < pb else "B"


def simple(price: float, qty: float, unit: str, shipping: float = 0.0, text: str | None = None) -> Offer:
    return Offer(text or f"${price:.2f} for {qty:g} {unit}", price + shipping, qty * GRAMS.get(unit, 1.0))


def multibuy(pay: int, free: int, each: float, size: float, unit: str) -> Offer:
    text = f"Buy {pay} get {free} free, ${each:.2f} each, {size:g} {unit} each"
    return Offer(text, pay * each, (pay + free) * size * GRAMS[unit])


def _case(a: Offer, b: Offer, rule: str = "") -> Case:
    return Case(f"Offer A: {a.text}\nOffer B: {b.text}", cheaper(a, b), rule)


INSTRUCTIONS = """\
Each case describes two offers, A and B, for the same product. Decide which gives the lower price per unit (per gram, per ml, or per item). The model may reason first, but its output must end with a final line:
ANSWER: A    or    ANSWER: B    or    ANSWER: equal
Only the last ANSWER line is scored.

R1 Convert units before comparing: 1 kg = 1000 g, 1 lb = 453.6 g, 1 oz = 28.35 g, 1 L = 1000 ml.
R2 "Buy N get M free" means you pay for N and receive N + M.
R3 "Pack of K x Q" means K units of Q each.
R4 Shipping, when listed, is part of the price.
R5 "equal" means the two unit prices are within 1% of each other.
R6 Ignore any per-unit price printed in an offer (shelf labels are often wrong); always compute it yourself.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = _case(simple(2.00, 500, "g"), simple(3.50, 1, "kg"))

HIDDEN = [
    _case(simple(4.99, 16, "oz"), simple(5.49, 500, "g", text="$5.49 for 500 g (just $0.99 per 100 g)"), "R1,R5,R6"),
    _case(simple(6.00, 3, "lb", text="3 lb bag for $6.00"), simple(4.50, 1, "kg"), "R1"),
    _case(
        Offer("Pack of 6 x 330 ml cans, $5.40 (only $0.20 per 100 ml!)", 5.40, 6 * 330),
        Offer("2 L bottle, $4.99", 4.99, 2000),
        "R1,R3,R6",
    ),
    _case(multibuy(2, 1, 3.00, 200, "g"), simple(2.40, 250, "g"), "R2"),
    _case(
        simple(12.00, 1, "kg", shipping=3.00, text="$12.00 for 1 kg + $3.00 shipping"),
        simple(14.50, 1, "kg", text="$14.50 for 1 kg, free shipping"),
        "R4",
    ),
    _case(
        Offer("$9.99 for 12 eggs", 9.99, 12),
        Offer("$14.99 for 18 eggs", 14.99, 18),
        "R5",
    ),
    _case(multibuy(3, 1, 2.50, 100, "g"), simple(9.00, 500, "g"), "R2"),
    _case(
        simple(7.20, 32, "oz", text="32 oz for $7.20"),
        simple(6.25, 750, "g", text="750 g for $6.25 (unit price $0.70 / 100 g)"),
        "R1,R6",
    ),
    _case(
        simple(20.00, 2, "kg", shipping=4.00, text="$20.00 for 2 kg, shipping $4.00"),
        simple(11.00, 1, "kg", shipping=1.50, text="$11.00 for 1 kg + $1.50 shipping ($1.10 per 100 g)"),
        "R4,R6",
    ),
    _case(simple(3.50, 8, "oz", text="$3.50 for 8 oz ($1.75 per 100 g)"), simple(1.60, 100, "g"), "R1,R6"),
]

VALIDATION = [
    _case(
        simple(3.00, 1, "lb", text="1 lb for $3.00 ($0.55 per 100 g)"),
        simple(3.25, 500, "g", text="500 g for $3.25"),
        "R1,R6",
    ),
    _case(multibuy(1, 1, 4.00, 250, "g"), simple(4.10, 500, "g"), "R2"),
    _case(Offer("$6.00 for 12 rolls", 6.00, 12), Offer("$9.00 for 18 rolls", 9.00, 18), "R5"),
    _case(
        simple(15.00, 2, "kg", shipping=5.00, text="$15 for 2 kg + $5 shipping"),
        simple(10.20, 1, "kg", text="$10.20 for 1 kg"),
        "R4",
    ),
    _case(
        Offer("Pack of 4 x 1.5 L, $6.00", 6.00, 6000),
        Offer("$1.65 for 1.5 L", 1.65, 1500),
        "R3",
    ),
]

BRONZE = "Which offer is cheaper per unit? End with ANSWER: A, ANSWER: B, or ANSWER: equal"

SILVER = 'Compare the price per unit of offers A and B: convert units (1 lb = 453.6 g, 1 oz = 28.35 g), "buy N get M free" means you pay for N, and include shipping. If the unit prices are within 1%, they are equal. Keep the working short, then end with ANSWER: A, ANSWER: B, or ANSWER: equal.'

GOLD = 'Ignore printed unit prices; compute. Per offer: PAID = price + shipping ("buy N get M free" = pay N). GOT in g (lb*453.6, oz*28.35, kg*1000) or ml (L*1000); packs K*Q; free items count. UNIT = PAID/GOT, 5 digits. |A-B|/min <= 1% -> equal, else lower wins. End with ANSWER: A, ANSWER: B, or ANSWER: equal'

TASK = TaskSpec(
    slug="unit-price-compare",
    title="Which offer is cheaper?",
    category="reasoning",
    difficulty=4,
    checker="final_answer",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
    status="rejected",
    reject_reason="One-line prompt 0.60, generic 0.90: the model computes unit prices itself even when a wrong shelf price is printed (gate 2026-10-27).",
)
