"""T3 — postal address parsing: unit styles, PO boxes, state names, Canada (plans/17)."""

import json

from app.task_bank.spec import Case, TaskSpec


def _j(street, unit, city, state, zip_, country="US") -> str:
    return json.dumps({"street": street, "unit": unit, "city": city, "state": state, "zip": zip_, "country": country})


INSTRUCTIONS = """\
Each case is one postal address on a single line. Output ONLY a JSON object:
{"street": ..., "unit": ..., "city": ..., "state": ..., "zip": ..., "country": ...}

R1 street: house number and street name copied exactly as written (keep abbreviations like St, Ave, NW), without the unit.
R2 unit: only the identifier of an apartment, suite, unit, or # ("Apt 4B", "#4B", "Suite 300" give "4B", "4B", "300"); null if there is none.
R3 state: the 2-letter postal code in uppercase (US state or Canadian province), even if the name is spelled out.
R4 zip: the ZIP or postal code exactly as written, including ZIP+4 ("20742-1234").
R5 PO boxes: street is "PO Box <number>" (also for "P.O. Box"), and unit is null.
R6 country: "US" unless the address names another country; then its 2-letter ISO code ("CA" for Canada).
R7 city: as written.

Each key is scored separately. Anything that is not a bare JSON object scores zero.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = Case("221 Baker Rd, Austin, TX 78701", _j("221 Baker Rd", None, "Austin", "TX", "78701"))

HIDDEN = [
    Case(
        "1600 Pennsylvania Ave NW, Washington, DC 20500",
        _j("1600 Pennsylvania Ave NW", None, "Washington", "DC", "20500"),
        "R1",
    ),
    Case(
        "742 Evergreen Terrace Apt 4B, Springfield, Illinois 62704",
        _j("742 Evergreen Terrace", "4B", "Springfield", "IL", "62704"),
        "R2,R3",
    ),
    Case(
        "350 Fifth Avenue, Suite 3000, New York, NY 10118",
        _j("350 Fifth Avenue", "3000", "New York", "NY", "10118"),
        "R2",
    ),
    Case("P.O. Box 1022, Bozeman, MT 59771", _j("PO Box 1022", None, "Bozeman", "MT", "59771"), "R5"),
    Case(
        "8 Maple St #12, College Park, Maryland 20742-1234",
        _j("8 Maple St", "12", "College Park", "MD", "20742-1234"),
        "R2,R3,R4",
    ),
    Case(
        "301 Front St W, Toronto, Ontario M5V 2T6, Canada",
        _j("301 Front St W", None, "Toronto", "ON", "M5V 2T6", "CA"),
        "R3,R6",
    ),
    Case(
        "55 Water Street Unit 7 Brooklyn NY 11201",
        _j("55 Water Street", "7", "Brooklyn", "NY", "11201"),
        "R1,R2",
    ),
    Case("1 Infinite Loop, Cupertino, CA 95014", _j("1 Infinite Loop", None, "Cupertino", "CA", "95014"), ""),
    Case(
        "2100 Main St., Ste. 210, Santa Monica, California 90405",
        _j("2100 Main St.", "210", "Santa Monica", "CA", "90405"),
        "R1,R2,R3",
    ),
    Case(
        "PO Box 77, Halifax, NS B3J 2K9, Canada",
        _j("PO Box 77", None, "Halifax", "NS", "B3J 2K9", "CA"),
        "R5,R6",
    ),
]

VALIDATION = [
    Case(
        "10 Downing Lane Apt. 3C, Portland, Oregon 97201",
        _j("10 Downing Lane", "3C", "Portland", "OR", "97201"),
        "R2,R3",
    ),
    Case("P.O. Box 9, Juneau, Alaska 99801", _j("PO Box 9", None, "Juneau", "AK", "99801"), "R3,R5"),
    Case(
        "1250 Rene-Levesque Blvd W, Suite 400, Montreal, Quebec H3B 4W8, Canada",
        _j("1250 Rene-Levesque Blvd W", "400", "Montreal", "QC", "H3B 4W8", "CA"),
        "R2,R3,R6",
    ),
    Case("77 Ocean Dr #5 Miami FL 33139-4401", _j("77 Ocean Dr", "5", "Miami", "FL", "33139-4401"), "R2,R4"),
    Case("4 Elm Court, Madison, WI 53703", _j("4 Elm Court", None, "Madison", "WI", "53703"), ""),
]

BRONZE = "Parse the address into JSON with street, unit, city, state, zip, country."

SILVER = "Parse the address into raw JSON (no code fences) with keys street, unit, city, state, zip, country. Use null for missing values."

GOLD = 'Raw JSON only: {"street","unit","city","state","zip","country"}. street exactly as written, without the unit. unit = identifier only ("Apt 4B"->"4B", "#12"->"12", "Ste. 210"->"210"), else null. PO Box: street "PO Box N", unit null. state: 2-letter code (provinces too). zip as written. country: 2-letter ISO, default "US".'

TASK = TaskSpec(
    slug="address-parse",
    title="Address → JSON",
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
)
