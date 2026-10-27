"""Task quality gate (plans/17): does a task separate bronze, silver, and gold prompts?

The pass/fail logic is pure so it can be unit-tested; `score_prompt` runs a prompt through the real executor.
The task-generation pipeline (plans/06) reuses both.
"""

import asyncio
import statistics
from dataclasses import dataclass, field
from difflib import SequenceMatcher

from app import checkers
from app.llm import LLMClient, Role
from app.task_bank.spec import Case, TaskSpec

GOLD_MIN = 0.8
BRONZE_MAX = 0.5
GOLD_OVER_SILVER = 0.2
SILVER_OVER_BRONZE = 0.1
CONSTANT_MAX = 0.4  # 3-label tasks can't go lower: with 10 cases one label covers >= 4
MAX_RUN_SPREAD = 0.1
VALIDATION_MIN = 0.7
OVERLAP_CHARS = 20
EPS = 1e-9  # scores are sums of tenths; compare thresholds with a little slack
INSTRUCTIONS_MAX = 1200


@dataclass
class TierResult:
    """Mean score over the task's cases, for each repeated run."""

    runs: list[float]
    per_case: list[list[float]] = field(default_factory=list)  # [run][case]
    outputs: list[list[str | None]] = field(default_factory=list)

    @property
    def mean(self) -> float:
        return statistics.fmean(self.runs)

    @property
    def spread(self) -> float:
        return max(self.runs) - min(self.runs)


def best_constant(task: TaskSpec) -> float:
    """Strongest single fixed output: each hidden answer, tried as the answer to every case."""
    cases = task.hidden

    def as_output(expected: str) -> str:
        return f"ANSWER: {expected}" if task.checker == "final_answer" else expected

    return max(
        statistics.fmean(checkers.score(task.checker, as_output(c.expected), h.expected) for h in cases) for c in cases
    )


def longest_overlap(prompt: str, cases: list[Case], allowed: str = "") -> int:
    """Longest run of hidden-case text that also appears in the prompt, ignoring text that is in `allowed`
    (the instructions and the visible sample): quoting the format players can see is not leakage."""
    best = 0
    for c in cases:
        for m in SequenceMatcher(None, prompt, c.input, autojunk=False).get_matching_blocks():
            if m.size > best and c.input[m.b : m.b + m.size] not in allowed:
                best = m.size
    return best


def checks(task: TaskSpec, tiers: dict[str, TierResult], constant: float, validation_gold: float | None) -> dict:
    """Every gate check from plans/17 → (passed, detail)."""
    b, s, g = tiers["bronze"].mean, tiers["silver"].mean, tiers["gold"].mean
    overlap = longest_overlap(task.gold, task.hidden, task.instructions + "\n" + task.sample.input)
    spread = max(t.spread for t in tiers.values())
    return {
        "solvable": (g >= GOLD_MIN - EPS, f"gold {g:.2f} ≥ {GOLD_MIN}"),
        "discriminating": (b <= BRONZE_MAX + EPS, f"bronze (one-line prompt) {b:.2f} ≤ {BRONZE_MAX}"),
        "tiers": (
            g - s >= GOLD_OVER_SILVER - EPS and s - b >= SILVER_OVER_BRONZE - EPS,
            f"gold−silver {g - s:+.2f} (≥ {GOLD_OVER_SILVER}), silver−bronze {s - b:+.2f} (≥ {SILVER_OVER_BRONZE})",
        ),
        "not_hardcodable": (constant <= CONSTANT_MAX + EPS, f"best constant {constant:.2f} ≤ {CONSTANT_MAX}"),
        "stable": (spread <= MAX_RUN_SPREAD + EPS, f"max run spread {spread:.2f} ≤ {MAX_RUN_SPREAD}"),
        "not_overfit": (
            overlap < OVERLAP_CHARS and (validation_gold is None or validation_gold >= VALIDATION_MIN - EPS),
            f"gold/hidden overlap {overlap} chars (< {OVERLAP_CHARS}), gold on validation "
            + ("n/a" if validation_gold is None else f"{validation_gold:.2f} (≥ {VALIDATION_MIN})"),
        ),
        "fits": (
            len(task.instructions) <= INSTRUCTIONS_MAX
            and len(task.instructions) > task.max_prompt_chars
            and all(len(p) <= task.max_prompt_chars for p in task.prompts().values()),
            f"instructions {len(task.instructions)} ≤ {INSTRUCTIONS_MAX} and > budget {task.max_prompt_chars}; "
            f"longest bot prompt {max(len(p) for p in task.prompts().values())} ≤ {task.max_prompt_chars}",
        ),
    }


def passed(results: dict) -> bool:
    return all(ok for ok, _ in results.values())


async def score_prompt(
    llm: LLMClient, prompt: str, cases: list[Case], checker: str, settings: dict, runs: int = 1
) -> TierResult:
    """Run `prompt` on every case `runs` times with the production executor settings."""
    jobs = [(r, c) for r in range(runs) for c in cases]
    results = await asyncio.gather(*(llm.chat(Role.EXECUTOR, prompt, c.input, settings) for _, c in jobs))
    per_case: list[list[float]] = [[] for _ in range(runs)]
    outputs: list[list[str | None]] = [[] for _ in range(runs)]
    for (r, c), res in zip(jobs, results, strict=True):
        per_case[r].append(checkers.score(checker, res.text, c.expected) if res.text is not None else 0.0)
        outputs[r].append(res.text if res.text is not None else f"<error: {res.error}>")
    return TierResult(runs=[statistics.fmean(x) for x in per_case], per_case=per_case, outputs=outputs)
