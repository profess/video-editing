"""Who won a scored match (plans/05). Pure functions: no I/O, so every rule is table-testable."""

from dataclasses import dataclass

# Prompts must differ by at least this share of the longer one for length to break an accuracy tie, so
# shaving a character or two can't decide a match (plans/05, D3).
LENGTH_TIEBREAK = 0.05
EPS = 1e-9


@dataclass(frozen=True)
class Side:
    user_id: int
    accuracy: float
    prompt_chars: int


@dataclass(frozen=True)
class Outcome:
    results: dict[int, str]  # user_id -> "win" | "loss" | "draw"
    decided_by: str  # "accuracy" | "length" | "draw"


def mean_scores(scores: dict[int, dict[int, float | None]]) -> dict[int, float]:
    """Per-user mean over cases, where None marks an errored case.

    A case that errored for *every* player is the provider's failure, not theirs: it is left out of all
    averages. A case that errored for only one player counts as 0 for that player (plans/05).
    """
    cases = {c for per_case in scores.values() for c in per_case}
    # Only meaningful with an opponent: solo practice keeps "an errored case scores 0" (plans/05 table).
    shared_failures = (
        {c for c in cases if all(per_case.get(c) is None for per_case in scores.values())} if len(scores) > 1 else set()
    )
    means = {}
    for user_id, per_case in scores.items():
        counted = [s or 0.0 for c, s in per_case.items() if c not in shared_failures]
        means[user_id] = sum(counted) / len(counted) if counted else 0.0
    return means


def decide(a: Side, b: Side) -> Outcome:
    if abs(a.accuracy - b.accuracy) > EPS:
        winner, loser = (a, b) if a.accuracy > b.accuracy else (b, a)
        return Outcome({winner.user_id: "win", loser.user_id: "loss"}, "accuracy")
    longer = max(a.prompt_chars, b.prompt_chars)
    if longer and abs(a.prompt_chars - b.prompt_chars) / longer >= LENGTH_TIEBREAK - EPS:
        winner, loser = (a, b) if a.prompt_chars < b.prompt_chars else (b, a)
        return Outcome({winner.user_id: "win", loser.user_id: "loss"}, "length")
    return Outcome({a.user_id: "draw", b.user_id: "draw"}, "draw")
