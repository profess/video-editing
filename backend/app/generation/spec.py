"""What the generation agent must hand to submit_task (plans/06). Validated before anything runs."""

from typing import Literal

from pydantic import BaseModel, Field, field_validator, model_validator

PROMPT_BUDGET = 400  # same budget as the handwritten bank (plans/00 D13)
CHECKERS = ("json_fields", "json_equal", "exact", "normalized", "final_answer")


class GeneratedSpec(BaseModel):
    title: str = Field(min_length=4, max_length=80)
    category: Literal["extraction", "classification", "transformation", "reasoning"]
    difficulty: int = Field(ge=1, le=5)
    instructions: str = Field(min_length=PROMPT_BUDGET + 1, max_length=1200)
    checker: Literal["json_fields", "json_equal", "exact", "normalized", "final_answer"]
    reference_solution: str = Field(min_length=20, max_length=20_000)
    inputs: list[str] = Field(min_length=12, max_length=16)
    edge_case_notes: list[str] = Field(default_factory=list, max_length=16)
    # The three bot prompts, all within the player's budget (plans/17): a lazy one-liner, a competent generic
    # prompt, and a targeted one.
    bronze: str = Field(min_length=10, max_length=PROMPT_BUDGET)
    silver: str = Field(min_length=10, max_length=PROMPT_BUDGET)
    gold: str = Field(min_length=10, max_length=PROMPT_BUDGET)

    @field_validator("inputs")
    @classmethod
    def distinct_inputs(cls, inputs: list[str]) -> list[str]:
        if len(set(inputs)) != len(inputs):
            raise ValueError("inputs must be distinct")
        if any(not i.strip() or len(i) > 3000 for i in inputs):
            raise ValueError("each input must be non-empty and at most 3000 characters")
        return inputs

    @model_validator(mode="after")
    def prompts_differ(self) -> "GeneratedSpec":
        if len({self.bronze, self.silver, self.gold}) != 3:
            raise ValueError("bronze, silver and gold prompts must differ")
        return self
