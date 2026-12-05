"""The operation registry: the single source for the edit API, the agent's tools, and dispatch.

Every edit is a registered, pure operation `fn(doc, params, ctx) -> OperationResult`.
Read-only tools (agent only) are registered too, with `mutates=False`, and return data.
See plans/completed/01-sprint-1-backend.md §3.
"""

import inspect
from collections.abc import Callable, Mapping
from dataclasses import dataclass, field
from typing import Any, Literal

from pydantic import BaseModel, ValidationError

from app.domain.document import AssetInfo, ProjectDocument
from app.domain.invariants import validate_document
from app.domain.types import AssetId, new_uuid


@dataclass
class EditContext:
    """Everything an operation may need beyond the document. Pure data plus an id source."""

    assets: Mapping[AssetId, AssetInfo]
    new_id: Callable[[], str] = field(default=new_uuid)
    actor: Literal["user", "agent"] = "user"


@dataclass
class OperationResult:
    document: ProjectDocument
    created_ids: list[str] = field(default_factory=list)


class OperationError(Exception):
    """An operation rejected its input. `rule` is a stable snake_case code."""

    def __init__(self, op: str, rule: str, message: str, field: str | None = None) -> None:
        super().__init__(message)
        self.op = op
        self.rule = rule
        self.message = message
        self.field = field

    def to_dict(self) -> dict[str, Any]:
        return {"op": self.op, "rule": self.rule, "field": self.field, "message": self.message}


MutatingFn = Callable[[ProjectDocument, Any, EditContext], OperationResult]
ReadFn = Callable[[ProjectDocument, Any, EditContext], Any]


@dataclass(frozen=True)
class OperationSpec:
    name: str
    params_model: type[BaseModel]
    fn: Callable[[ProjectDocument, Any, EditContext], Any]
    mutates: bool
    agent: bool = True
    """False hides the operation from the agent's tools (HTTP API only), e.g. track
    operations until the agent's multi-track tools land (plans/07-a1 §4.6)."""

    @property
    def description(self) -> str:
        """The params model's docstring as one paragraph: the LLM tool description."""
        return " ".join(inspect.cleandoc(self.params_model.__doc__ or self.name).split())


REGISTRY: dict[str, OperationSpec] = {}


def operation(
    name: str, params: type[BaseModel], mutates: bool = True, agent: bool = True
) -> Callable[[Callable[..., Any]], Callable[..., Any]]:
    """Register `fn` as operation `name` whose parameters are validated by `params`."""

    def decorator(fn: Callable[..., Any]) -> Callable[..., Any]:
        if name in REGISTRY:
            raise ValueError(f"operation {name} registered twice")
        REGISTRY[name] = OperationSpec(
            name=name, params_model=params, fn=fn, mutates=mutates, agent=agent
        )
        return fn

    return decorator


def mutating_operations() -> list[OperationSpec]:
    return [spec for spec in REGISTRY.values() if spec.mutates]


def get_spec(name: str) -> OperationSpec:
    spec = REGISTRY.get(name)
    if spec is None:
        raise OperationError(name, "unknown_operation", f"unknown operation {name!r}")
    return spec


def parse_params(spec: OperationSpec, params: Mapping[str, Any] | BaseModel) -> BaseModel:
    """Validate raw params against the operation's model, as an OperationError on failure."""
    if isinstance(params, spec.params_model):
        return params
    raw = params.model_dump() if isinstance(params, BaseModel) else params
    try:
        return spec.params_model.model_validate(raw)
    except ValidationError as exc:
        first = exc.errors()[0]
        loc = ".".join(str(part) for part in first["loc"]) or None
        raise OperationError(spec.name, "params_invalid", first["msg"], field=loc) from exc


def apply_operation(
    doc: ProjectDocument,
    name: str,
    params: Mapping[str, Any] | BaseModel,
    ctx: EditContext,
) -> OperationResult:
    """Validate params, apply a mutating operation to a copy of `doc`, and check invariants."""
    spec = get_spec(name)
    if not spec.mutates:
        raise OperationError(name, "not_an_edit", f"{name} is read-only and cannot edit")
    parsed = parse_params(spec, params)
    result: OperationResult = spec.fn(doc.model_copy(deep=True), parsed, ctx)
    result.document.sort()
    validate_document(result.document, ctx.assets)
    return result


def run_read_tool(
    doc: ProjectDocument, name: str, params: Mapping[str, Any], ctx: EditContext
) -> Any:
    spec = get_spec(name)
    if spec.mutates:
        raise OperationError(name, "not_read_only", f"{name} is an edit, not a read-only tool")
    return spec.fn(doc, parse_params(spec, params), ctx)
