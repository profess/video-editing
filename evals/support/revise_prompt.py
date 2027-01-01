"""The user prompt of a Revise job (plan 09 §4.4, P9-l). Pure: the job handler and the footage
eval (case F7) both call it.

The agent stays stateless: instead of a stored conversation, a revision gets the original
request, the previous proposal's reply and operations (bounded), and every piece of feedback so
far, oldest first.
"""

import json
from collections.abc import Sequence
from typing import Any

MAX_REPLY_CHARS = 4000
MAX_OPERATION_LINES = 50
MAX_IDS = 10
STALE_NOTE = (
    "Note: the project was edited after the previous proposal was made. Its operations were "
    "made against an older version, so their times and ids may not match the current project."
)


def _short_params(operation: dict[str, Any]) -> dict[str, Any]:
    """The params without what can be very long: up to 500 captions or ids each."""
    params: dict[str, Any] = operation.get("params", {})
    captions = params.get("captions")
    if operation.get("op") == "add_captions" and captions:
        return {
            "mode": params.get("mode"),
            "count": len(captions),
            "start_ms": min(c["start_ms"] for c in captions),
            "end_ms": max(c["start_ms"] + c["duration_ms"] for c in captions),
            "style": params.get("style"),
        }
    ids = params.get("text_ids")
    if ids and len(ids) > MAX_IDS:
        return {**params, "text_ids": f"{len(ids)} texts"}
    return params


def _operation_line(operation: dict[str, Any]) -> str:
    params = json.dumps(_short_params(operation), separators=(",", ":"), sort_keys=True)
    return f"- {operation.get('op', '?')} {params}"


def build_revise_prompt(
    root_prompt: str,
    feedback_history: Sequence[str],
    previous_reply: str,
    previous_operations: Sequence[dict[str, Any]],
    stale: bool,
) -> str:
    """The prompt for a revision. Prior operations are context only: the agent edits the current
    project from scratch and every call is validated as usual."""
    reply = previous_reply
    if len(reply) > MAX_REPLY_CHARS:
        reply = reply[:MAX_REPLY_CHARS] + "…"
    lines = [_operation_line(op) for op in previous_operations[:MAX_OPERATION_LINES]]
    extra = len(previous_operations) - MAX_OPERATION_LINES
    if extra > 0:
        lines.append(f"…and {extra} more")
    parts = [
        "Revise your previous proposal. The current project is shown in the system prompt; make "
        "the whole edit again on it, changed to follow the feedback.",
        f"Original request:\n{root_prompt}",
        f"Your previous reply:\n{reply}",
        "Your previous operations:\n" + ("\n".join(lines) if lines else "(none)"),
    ]
    if stale:
        parts.append(STALE_NOTE)
    feedback = "\n".join(f"{i}. {text}" for i, text in enumerate(feedback_history, start=1))
    parts.append(f"The user's feedback (oldest first; follow all of it):\n{feedback}")
    return "\n\n".join(parts)
