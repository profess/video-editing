"""Agent job results (plan 09 §4.1, P9-j): a discriminated union on `kind`.

Normal (`apply`) jobs save their edits and report the new `version`; Plan (`propose`) jobs save
nothing and carry a proposal the user reviews and applies later (`services/agent_proposals`).
Kept here, not in `app.api`, so `jobs/handlers` and the services can build and read them.
"""

from typing import Annotated, Any, Literal

from pydantic import BaseModel, Field

from app.domain.document import ProjectDocument

PROPOSAL_FORMAT = 1
"""Written by new proposals. Bump when a document or operation change makes stored proposals
unreplayable; the frontend's supported-format constant changes in the same commit."""
SUPPORTED_PROPOSAL_FORMATS = frozenset({PROPOSAL_FORMAT})
MAX_PROPOSAL_BYTES = 1024 * 1024
"""Size cap on the JSON-encoded `proposal` object (both documents included)."""


class AgentOperationOut(BaseModel):
    """One operation the agent applied, in `services/edits.AppliedOperation.to_dict()` form.
    `created_ids` are in the order `new_id()` was called: the only source of ids for replay."""

    op: str
    params: dict[str, Any]
    created_ids: list[str]


class AppliedAgentResult(BaseModel):
    """Normal mode: the edits were saved as one undo group at `version`."""

    kind: Literal["applied"] = "applied"
    reply: str
    operations: list[AgentOperationOut]
    version: int
    llm_calls: int
    looked_at: list[dict[str, Any]]


class Proposal(BaseModel):
    format: int
    base_version: int
    operations: list[AgentOperationOut]
    document_before: ProjectDocument
    document_after: ProjectDocument


class ProposalAgentResult(BaseModel):
    """Plan mode: nothing was saved. `proposal` is null when the agent made no edits;
    `applied_version` is set once `POST /jobs/{id}/apply` saved it. No `version` field."""

    kind: Literal["proposal"] = "proposal"
    reply: str
    llm_calls: int
    looked_at: list[dict[str, Any]]
    proposal: Proposal | None
    applied_version: int | None = None


AgentJobResult = Annotated[AppliedAgentResult | ProposalAgentResult, Field(discriminator="kind")]
