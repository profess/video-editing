"""Tool definitions for the LLM: every registered operation and read tool (plan 01 §6.2),
plus the perception tools (plan 03 §4.7)."""

from typing import Any

import app.operations  # noqa: F401  (registers operations)
from app.agent.llm import ToolDef
from app.agent.perception import PERCEPTION_TOOLS, PerceptionSpec
from app.operations.registry import REGISTRY, OperationSpec


def _inline_refs(node: Any, defs: dict[str, Any]) -> Any:
    """Replace every {"$ref": "#/$defs/X"} with the definition, and drop titles."""
    if isinstance(node, dict):
        if "$ref" in node:
            target = defs[node["$ref"].split("/")[-1]]
            merged = {
                **_inline_refs(target, defs),
                **{k: v for k, v in node.items() if k != "$ref"},
            }
            return _inline_refs(merged, defs)
        return {
            key: _inline_refs(value, defs)
            for key, value in node.items()
            if key not in ("$defs", "title")
        }
    if isinstance(node, list):
        return [_inline_refs(item, defs) for item in node]
    return node


def flat_schema(model: type) -> dict[str, Any]:
    schema = model.model_json_schema()  # type: ignore[attr-defined]
    flat: dict[str, Any] = _inline_refs(schema, schema.get("$defs", {}))
    flat.pop("description", None)  # the tool description already carries it
    flat.setdefault("properties", {})
    flat["type"] = "object"
    return flat


def tool_definitions(*, vision: bool) -> list[ToolDef]:
    """Every agent tool. Without `vision`, perception tools that return images are left out,
    so a text-only model is never offered them (plan 06)."""
    specs: list[OperationSpec | PerceptionSpec] = [
        *(spec for spec in REGISTRY.values() if spec.agent),
        *(spec for spec in PERCEPTION_TOOLS.values() if vision or not spec.needs_vision),
    ]
    return [
        {
            "type": "function",
            "function": {
                "name": spec.name,
                "description": spec.description,
                "parameters": flat_schema(spec.params_model),
            },
        }
        for spec in specs
    ]
