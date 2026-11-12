"""Tool definitions for the LLM, generated from the operation registry (plan §6.2)."""

from typing import Any

import app.operations  # noqa: F401  (registers operations)
from app.agent.llm import ToolDef
from app.operations.registry import REGISTRY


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


def tool_definitions() -> list[ToolDef]:
    return [
        {
            "type": "function",
            "function": {
                "name": spec.name,
                "description": spec.description,
                "parameters": flat_schema(spec.params_model),
            },
        }
        for spec in REGISTRY.values()
    ]
