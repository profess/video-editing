"""Edit operations. Importing this package registers every operation in REGISTRY."""

from app.operations import (  # noqa: F401  (importing registers each operation)
    add_clip,
    add_text,
    delete_clip,
    delete_text,
    move_clip,
    read_tools,
    remove_ranges,
    split_clip,
    tracks,
    trim_clip,
    update_text,
)
from app.operations.registry import (
    REGISTRY,
    EditContext,
    OperationError,
    OperationResult,
    apply_operation,
    mutating_operations,
    run_read_tool,
)

__all__ = [
    "REGISTRY",
    "EditContext",
    "OperationError",
    "OperationResult",
    "apply_operation",
    "mutating_operations",
    "run_read_tool",
]
