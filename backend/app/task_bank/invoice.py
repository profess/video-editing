"""T1 — invoice extraction with EU formats, competing dates, and nulls (plans/17)."""

import json

from app.task_bank.spec import Case, TaskSpec


def _j(vendor: str | None, date: str | None, total: float | None, currency: str | None) -> str:
    return json.dumps({"vendor": vendor, "date": date, "total": total, "currency": currency}, ensure_ascii=False)


INSTRUCTIONS = """\
Each case is the text of an invoice, receipt, or statement. Output ONLY a JSON object:
{"vendor": ..., "date": ..., "total": ..., "currency": ...}

R1 vendor: the name of the business that issued the document, copied exactly as written (keep suffixes like GmbH, Ltd., LLP).
R2 date: the date the document was issued, as "YYYY-MM-DD" (not an order date or due date). Numeric dates are month-first in English documents and day-first in every other language; two-digit years mean 20xx.
R3 total: the final amount the customer must pay, after tax, fees, discounts, and credits, as a JSON number (no symbols, no thousands separators; "1.234,50" means 1234.5).
R4 currency: the 3-letter ISO code. Use a written code if there is one; otherwise € = EUR, £ = GBP, CA$ = CAD, and a bare $ is always USD, wherever the business is.
R5 If a field does not appear in the document, use null. Never guess.

Each key is scored separately. Anything that is not a bare JSON object (code fences, prose) scores zero.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = Case(
    "ACME Office Supplies\nInvoice #1043\nDate: 01/15/2026\nPrinter paper x2 @ $10.00\nTotal: $20.00",
    _j("ACME Office Supplies", "2026-01-15", 20.0, "USD"),
)

HIDDEN = [
    Case(
        "Coastline Kayak Rentals\nVancouver, BC\nInvoice date: 2026-05-02\nRental (2 days): $180.00\n"
        "GST 5%: $9.00\nTotal: $189.00",
        _j("Coastline Kayak Rentals", "2026-05-02", 189.0, "USD"),
        "R4",
    ),
    Case(
        "Müller Bürobedarf GmbH\nRechnung Nr. 2026-0117\nRechnungsdatum: 14.03.2026\n"
        "Nettobetrag: 1.037,39 €\nMwSt 19%: 197,11 €\nGesamtbetrag: 1.234,50 €",
        _j("Müller Bürobedarf GmbH", "2026-03-14", 1234.5, "EUR"),
        "R1,R3,R4",
    ),
    Case(
        "Atelier Dubois SARL\nFacture n° F-2291\nDate d'échéance : 05/03/2026\nDate de facture : 03/02/2026\n"
        "Total HT : 1 925,00 €\nTVA 20 % : 385,00 €\nTotal TTC : 2 310,00 €",
        _j("Atelier Dubois SARL", "2026-02-03", 2310.0, "EUR"),
        "R2,R3",
    ),
    Case(
        "Orion Electronics\nOrder Date: 02/01/2026\nInvoice Date: 02/09/2026\nDue Date: 03/11/2026\n"
        "Laptop stand 1 x 49.99\nUSB-C hub 1 x 34.99\nTotal Due: $84.98",
        _j("Orion Electronics", "2026-02-09", 84.98, "USD"),
        "R2",
    ),
    Case(
        "Greenfield Landscaping\nInvoice Date: April 2, 2026\nLawn service (April): $350.00\nTotal: $350.00\n"
        "Loyalty discount (10%): -$35.00\nAmount Due: $315.00",
        _j("Greenfield Landscaping", "2026-04-02", 315.0, "USD"),
        "R3",
    ),
    Case(
        "Harbor Dental Group\nStatement issued March 3rd, 2026\nCleaning ............ 120.00\n"
        "X-ray ............... 85.00\nBalance due: 205.00",
        _j("Harbor Dental Group", "2026-03-03", 205.0, None),
        "R4,R5",
    ),
    Case(
        "Maple Leaf Movers Ltd.\nToronto, ON\nInvoice date: 2026-01-22\nMoving services: CA$1,450.00\n"
        "HST (13%): CA$188.50\nTotal: CA$1,638.50",
        _j("Maple Leaf Movers Ltd.", "2026-01-22", 1638.5, "CAD"),
        "R1,R4",
    ),
    Case(
        "INVOICE\nBill to: Sam Lee, 12 Oak St\nDate: 01/15/2026\nWeb design (10 h @ $85): $850.00\nTotal: $850.00\n\n"
        "Thank you for your business!\nPixelForge Studio · pixelforge.example",
        _j("PixelForge Studio", "2026-01-15", 850.0, "USD"),
        "R1",
    ),
    Case(
        "Blue Lantern Cafe\nRECEIPT\n2x Latte 9.50\n1x Croissant 3.25\nTOTAL $12.75\nThank you!",
        _j("Blue Lantern Cafe", None, 12.75, "USD"),
        "R5",
    ),
    Case(
        "Bäckerei Schulz\nDatum: 03.04.26\n2 Brote 7,80\n4 Brezeln 10,60\nSumme: 18,40 €",
        _j("Bäckerei Schulz", "2026-04-03", 18.4, "EUR"),
        "R2,R3",
    ),
]

VALIDATION = [
    Case(
        "Café Lumière\nTicket de caisse\n12/03/2026\n2 café crème 7,00 €\nTotal 7,00 €",
        _j("Café Lumière", "2026-03-12", 7.0, "EUR"),
        "R2,R3",
    ),
    Case(
        "Oak & Iron Builders LLC\nInvoice Date: 04/06/26\nProject total: $12,000.00\n"
        "Deposit received: -$3,000.00\nBalance due: $9,000.00",
        _j("Oak & Iron Builders LLC", "2026-04-06", 9000.0, "USD"),
        "R2,R3",
    ),
    Case(
        "Statement\nDate: 02/04/2026\nAmount owed: 99.00\nRiverbend Utilities",
        _j("Riverbend Utilities", "2026-02-04", 99.0, None),
        "R1,R5",
    ),
    Case(
        "Sakura Trading K.K.\nInvoice date: 2026-02-10\nTotal: JPY 128,000",
        _j("Sakura Trading K.K.", "2026-02-10", 128000, "JPY"),
        "R4",
    ),
    Case(
        "Nordic Gear AB\nFakturadatum: 2026-03-03\nSumma: 1 250,00 kr\nVarav moms: 250,00 kr\nAtt betala: 1 250,00 SEK",
        _j("Nordic Gear AB", "2026-03-03", 1250.0, "SEK"),
        "R3,R4",
    ),
]

BRONZE = "Extract vendor, date (YYYY-MM-DD), total (number) and currency (ISO code) from the invoice as JSON."

SILVER = "Extract from the invoice a JSON object with keys vendor, date (YYYY-MM-DD), total (number), currency (ISO code). Use null if missing. Output only raw JSON, no code fences."

GOLD = 'Raw JSON only (no ```): {"vendor","date","total","currency"}. vendor: issuer exactly as written (may be only in the footer). date: ISSUE date as YYYY-MM-DD, never due/order date; non-English numeric dates are day-first; 2-digit year = 20xx. total: final amount still payable as a JSON number, e.g. 1234.5. currency: €=EUR £=GBP CA$=CAD; bare $ is ALWAYS USD; no symbol/code -> null.'

TASK = TaskSpec(
    slug="invoice-extract-v2",
    title="Invoice → JSON (international)",
    category="extraction",
    difficulty=3,
    checker="json_fields",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
    status="rejected",
    reject_reason="A generic prompt already scores 0.97: qwen3-small's defaults match every convention except 'bare $ is USD', so there is no room for skill (gate 2026-10-27).",
)
