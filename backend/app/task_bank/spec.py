"""Shape of a handwritten ranked task (plans/17)."""

from dataclasses import dataclass, field


@dataclass(frozen=True)
class Case:
    input: str
    expected: str
    rule: str = ""  # which instruction rule this case tests, e.g. "R1,R3"


@dataclass(frozen=True)
class TaskSpec:
    slug: str
    title: str
    category: str
    difficulty: int
    checker: str
    instructions: str
    sample: Case
    hidden: list[Case]
    # Written after the gold prompt was frozen; only the gate uses them (overfitting check).
    validation: list[Case]
    # Bot prompts (plans/08), all within the prompt budget. Bronze is the one-line prompt a lazy player types.
    bronze: str
    silver: str
    gold: str
    # Set from the gate report (plans/results/task-bank-*.md). Only "valid" tasks are playable.
    status: str = "valid"
    reject_reason: str | None = None
    # Smaller than the instructions on purpose: pasting them is not possible, so the skill is choosing which
    # rules the model needs to be told (plans/00 D13).
    max_prompt_chars: int = 400
    tags: list[str] = field(default_factory=list)

    def prompts(self) -> dict[str, str]:
        return {"bronze": self.bronze, "silver": self.silver, "gold": self.gold}
