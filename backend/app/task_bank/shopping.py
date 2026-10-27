"""T6 — merge a messy shopping list: plurals, unit conversion, crossed-out lines (plans/17)."""

import json

from app.task_bank.spec import Case, TaskSpec


def _j(**items: tuple[float, str]) -> str:
    return json.dumps({k.replace("_", " "): {"qty": q, "unit": u} for k, (q, u) in items.items()})


INSTRUCTIONS = """\
Each case is a shopping list, one entry per line. Output ONLY a JSON object that maps each item to its total:
{"<item>": {"qty": <number>, "unit": "g" | "ml" | "count"}, ...}

R1 Item names are lowercase and singular ("Eggs" and "egg" are both "egg"; "strawberries" is "strawberry"). Multi-word names stay multi-word ("olive oil").
R2 Units: kg is converted to g (x1000), L to ml (x1000). A plain number, "x3", "a", "a pair of" (2), "a dozen" (12), and "half a dozen" (6) are count.
R3 An entry with no quantity counts as 1.
R4 Entries for the same item are added together. Different items stay separate ("milk" and "oat milk").
R5 Crossed-out entries, written ~~like this~~, are ignored completely.

Each item is scored separately; a missing, extra, or wrong item counts against you. Anything that is not a bare JSON object scores zero.

Your prompt may be at most 400 characters, so you cannot paste these instructions: decide what the model needs to be told."""

SAMPLE = Case("carrots x4\ncarrot\nmilk 1 L", _j(carrot=(5, "count"), milk=(1000, "ml")))

HIDDEN = [
    Case(
        "eggs x6\nmilk 1L\n6 more eggs\nbread",
        _j(egg=(12, "count"), milk=(1000, "ml"), bread=(1, "count")),
        "R1,R2,R3,R4",
    ),
    Case(
        "2 tomatoes\n500g flour\n1.5 kg flour\na tomato\n~~sugar 200g~~",
        _j(tomato=(3, "count"), flour=(2000, "g")),
        "R2,R4,R5",
    ),
    Case(
        "a dozen eggs\nhalf a dozen bagels\nbutter 250 g\negg",
        _j(egg=(13, "count"), bagel=(6, "count"), butter=(250, "g")),
        "R2,R3",
    ),
    Case(
        "olive oil 750ml\nOlive oil 0.5 L\nlemons x3\nlemon\n~~garlic~~\ngarlic",
        _j(olive_oil=(1250, "ml"), lemon=(4, "count"), garlic=(1, "count")),
        "R1,R2,R5",
    ),
    Case(
        "Bananas: 5\nbanana\nyogurts 4\nspinach 200g\nspinach 0.3kg",
        _j(banana=(6, "count"), yogurt=(4, "count"), spinach=(500, "g")),
        "R1,R2,R4",
    ),
    Case(
        "rice 2kg\nrice 500 g\nchicken breasts x2\nchicken breast\n~~soy sauce 100ml~~",
        _j(rice=(2500, "g"), chicken_breast=(3, "count")),
        "R1,R2,R5",
    ),
    Case("apples\napples\napples", _j(apple=(3, "count")), "R3,R4"),
    Case(
        "berries 300g\nstrawberries 250 g\nberry 0.2kg",
        _j(berry=(500, "g"), strawberry=(250, "g")),
        "R1,R2,R4",
    ),
    Case(
        "coffee 1kg\n~~coffee 1kg~~\nmilk 2 L\noat milk 1L\nmilk 500ml",
        _j(coffee=(1000, "g"), milk=(2500, "ml"), oat_milk=(1000, "ml")),
        "R4,R5",
    ),
    Case(
        "a pair of avocados\navocado\n3 onions\nonion x2\nwater 1.5L",
        _j(avocado=(3, "count"), onion=(5, "count"), water=(1500, "ml")),
        "R2,R4",
    ),
]

VALIDATION = [
    Case("potatoes 1kg\npotato 500g\n~~potatoes 2kg~~\nleek", _j(potato=(1500, "g"), leek=(1, "count")), "R2,R5"),
    Case("half a dozen eggs\n2 eggs\njuice 1L\njuice 250ml", _j(egg=(8, "count"), juice=(1250, "ml")), "R2,R4"),
    Case("peaches x2\npeach\ncream 200 ml\n~~cream 200 ml~~", _j(peach=(3, "count"), cream=(200, "ml")), "R1,R5"),
    Case("a pair of socks\nsocks x2\nshampoo 0.4 L", _j(sock=(4, "count"), shampoo=(400, "ml")), "R2"),
    Case("cherries 250g\ncherry 0.25 kg\nflour\nflour", _j(cherry=(500, "g"), flour=(2, "count")), "R1,R3"),
]

BRONZE = 'Merge the shopping list into JSON {"item": {"qty": n, "unit": "g"|"ml"|"count"}}.'

SILVER = 'Merge the shopping list into raw JSON {"item": {"qty": number, "unit": "g"|"ml"|"count"}}. Combine duplicates, convert kg to g and L to ml, skip crossed-out lines. No code fences.'

GOLD = 'Output raw JSON only, like {"egg": {"qty": 12, "unit": "count"}, "flour": {"qty": 1500, "unit": "g"}}. Keys: lowercase SINGULAR item names ("berries" -> "berry"). Ignore ~~crossed~~ lines. kg*1000 -> g, L*1000 -> ml; "a dozen" = 12, "half a dozen" = 6, "a pair of" = 2; no amount = 1 count. Add up all lines for the same item.'

TASK = TaskSpec(
    slug="shopping-list-merge",
    title="Merge a shopping list",
    category="transformation",
    difficulty=4,
    checker="json_fields",
    instructions=INSTRUCTIONS,
    sample=SAMPLE,
    hidden=HIDDEN,
    validation=VALIDATION,
    bronze=BRONZE,
    silver=SILVER,
    gold=GOLD,
)
