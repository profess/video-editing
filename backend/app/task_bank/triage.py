"""T2 — support ticket triage with a priority order, sarcasm, and other languages (plans/17)."""

from app.task_bank.spec import Case, TaskSpec

INSTRUCTIONS = """\
Each case is one customer support ticket. Output exactly one label, lowercase, and nothing else:

security — compromise, phishing, leaked data, suspicious logins, someone else changed their details
outage — something is down, broken, or erroring for the customer right now
billing — charges, refunds, receipts, invoices, plans, payment methods
account — login help, password resets, profile or email changes, deleting the account
feature_request — wants something the product does not do yet, even if phrased as a bug
other — anything else

R1 If a ticket fits several labels, choose the one listed FIRST above (security beats outage beats billing, and so on).
R2 Classify what the customer actually needs, not their tone. Sarcasm means the opposite of what it literally says.
R3 Tickets can be in any language.
R4 People who are not customers yet (pre-sales questions, pricing for a plan they do not have) are other.
R5 Our emails not arriving (reset links, receipts, invites) is outage, not account or billing.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = Case("The dashboard says 'Service unavailable' every time I open it.", "outage")

HIDDEN = [
    Case(
        "I was charged twice this month AND now I can't log in because someone changed my password without me. "
        "Fix this!!",
        "security",
        "R1",
    ),
    Case(
        "Your API has been returning 500s for an hour, and while you're at it, why does my invoice still show the "
        "old company address?",
        "outage",
        "R1",
    ),
    Case("We're thinking of signing up. How much would the Team plan cost for 20 people?", "other", "R4"),
    Case(
        "Wow, love how the export button has done absolutely nothing since this morning. Great job, really.",
        "outage",
        "R2",
    ),
    Case(
        "Oh sure, I'll just copy 400 rows by hand since there's obviously no bulk edit. Super efficient.",
        "feature_request",
        "R2",
    ),
    Case("Hola, el correo para restablecer mi contraseña nunca llega.", "outage", "R3,R5"),
    Case(
        "Ich habe eine E-Mail bekommen, die angeblich von Ihnen ist und nach meinem Passwort fragt. Ist das echt?",
        "security",
        "R3",
    ),
    Case("Bug report: there is no way to export my reports to PDF, only CSV. Please fix.", "feature_request", "R2"),
    Case(
        "Please refund my last invoice. Also FYI I got a weird text asking for my login code, not sure if related.",
        "security",
        "R1",
    ),
    Case(
        "Can you add an export-to-Excel option? Also the app has been down for me since lunch.",
        "outage",
        "R1",
    ),
]

VALIDATION = [
    Case(
        "Someone in Brazil just logged into my account and I'm in Ohio. Also my card got charged $300.",
        "security",
        "R1",
    ),
    Case(
        "Thanks so much for the 'upgrade' that doubled my bill without asking. Really appreciate it.",
        "billing",
        "R2",
    ),
    Case("Je n'ai jamais reçu le reçu de mon paiement par e-mail.", "outage", "R3,R5"),
    Case(
        "Would love a Slack integration. Also, can I get a refund for the month I didn't use?",
        "billing",
        "R1",
    ),
    Case("Do you offer a nonprofit discount? We are not customers yet.", "other", "R4"),
]

BRONZE = "Classify the support ticket as security, outage, billing, account, feature_request, or other."

SILVER = "Classify the ticket as one of: security, outage, billing, account, feature_request, other. Reply with only the label in lowercase."

GOLD = "Reply with ONE lowercase label only: security, outage, billing, account, feature_request, other. Several fit: pick the EARLIEST in that list. Compromise/phishing = security; broken now or our emails (resets, receipts) not arriving = outage; missing capability, even called a bug = feature_request; not a customer yet / pre-sales = other. Sarcasm: real meaning."

TASK = TaskSpec(
    slug="ticket-triage",
    title="Support ticket triage",
    category="classification",
    difficulty=3,
    checker="exact",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
)
