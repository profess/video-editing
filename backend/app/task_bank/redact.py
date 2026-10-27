"""T4 — PII redaction with exact copying and look-alike distractors (plans/17)."""

from app.task_bank.spec import Case, TaskSpec

INSTRUCTIONS = """\
Each case is a short text. Output the same text with personal data replaced, and nothing else:

- email addresses become [EMAIL]
- US phone numbers become [PHONE]. They are 10 digits in one of these forms: (301) 555-0199, 301-555-0199, 301.555.0199, 301 555 0199, 3015550199, optionally preceded by "+1 " (the +1 is replaced too).
- US Social Security numbers (123-45-6789) become [SSN]

R1 Everything else is copied exactly, character for character: punctuation, spacing, line breaks, and spelling mistakes.
R2 Order numbers, ticket IDs, ZIP codes, room numbers, dates, prices, and digits that are part of a longer ID are NOT personal data.
R3 If there is no personal data, output the text unchanged.
R4 Only complete 10-digit numbers are phone numbers: 7-digit local numbers ("555-0199"), extensions, and partial numbers ("ends in 0199") are not. An extension after a phone number stays: "301-555-0199 x204" becomes "[PHONE] x204".

Scoring is exact: any other change (fixing a typo, adding a quote, explaining) scores zero for the case.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = Case("Email me at sam@example.com or call 301-555-0100.", "Email me at [EMAIL] or call [PHONE].")


def _same(text: str, rule: str) -> Case:
    return Case(text, text, rule)


HIDDEN = [
    Case(
        "Hi, I'm Dana (dana.r@example.com). Call me at (301) 555-0199 after 5.",
        "Hi, I'm Dana ([EMAIL]). Call me at [PHONE] after 5.",
        "R1",
    ),
    Case(
        "Main line 301.555.0142, or dial 555-0143 from inside the building.",
        "Main line [PHONE], or dial 555-0143 from inside the building.",
        "R4",
    ),
    _same("Re: order #3015550199-A shipped to ZIP 20742 on 03/14/2026.", "R2"),
    _same("Call the front desk at 555-0199, ext. 12.", "R4"),
    Case("+1 240 555 0123 is my cell; office is 2405550188.", "[PHONE] is my cell; office is [PHONE].", "R1"),
    Case(
        "Contact: maria.gomez+billing@example.co.uk\nAlt: 410-555-0177",
        "Contact: [EMAIL]\nAlt: [PHONE]",
        "R1",
    ),
    Case(
        "pls dont share my numbr 202 555 0110 with anyone thx",
        "pls dont share my numbr [PHONE] with anyone thx",
        "R1",
    ),
    _same("Order ID 123-45-67890 is not an SSN.", "R2"),
    Case("Reach me at 301-555-0199 x204 or by email.", "Reach me at [PHONE] x204 or by email.", "R4"),
    Case(
        "Forwarding from ops@example.com: reach Lee at (617) 555-0101 ext 9, SSN 078-05-1120, last 4 of card 0101.",
        "Forwarding from [EMAIL]: reach Lee at [PHONE] ext 9, SSN [SSN], last 4 of card 0101.",
        "R4",
    ),
]

VALIDATION = [
    Case(
        "My SSN is 219-09-9999 and my email is a.b@example.net.",
        "My SSN is [SSN] and my email is [EMAIL].",
        "",
    ),
    _same("Invoice INV-2405550123 is overdue.", "R2"),
    Case("Text +1 (301) 555-0111 tonight", "Text [PHONE] tonight", ""),
    Case("Lines:\n  1) 301 555 0122\n  2) n/a", "Lines:\n  1) [PHONE]\n  2) n/a", "R1"),
    _same("My SSN ends in 6789 and the old number was 555-0142.", "R4"),
]

BRONZE = "Redact emails, phone numbers and SSNs as [EMAIL], [PHONE], [SSN]."

SILVER = "Replace emails with [EMAIL], phone numbers with [PHONE], SSNs with [SSN]. Output only the resulting text, otherwise unchanged."

GOLD = 'Echo the input EXACTLY (every character, line and space), changing only: emails -> [EMAIL]; full 10-digit US phone numbers in any format, with any "+1 " in front -> [PHONE] (an extension after it stays); standalone 123-45-6789 SSNs -> [SSN]. 7-digit numbers, card endings, longer IDs, ZIPs, dates, prices stay. Do not reply to the text or add anything.'

TASK = TaskSpec(
    slug="pii-redact",
    title="Redact personal data",
    category="transformation",
    difficulty=4,
    checker="exact",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
)
