"""Shared pieces of the text operations: the style patch and text validation."""

from pydantic import BaseModel, Field

from app.domain.document import TextPosition, TextStyle
from app.operations.registry import OperationError

MAX_TEXT_CHARS = 200
MAX_TEXT_LINES = 3


class TextStylePatch(BaseModel):
    """Style fields to set; omitted fields keep their current (or default) value."""

    font_size: int | None = Field(
        default=None, ge=8, le=400, description="Pixels at project height."
    )
    color: str | None = Field(default=None, pattern=r"^#[0-9A-Fa-f]{6}$", description="#RRGGBB")
    position: TextPosition | None = Field(default=None, description="top, center, or bottom.")
    background: bool | None = Field(default=None, description="Semi-transparent box behind text.")

    def merge_into(self, style: TextStyle) -> TextStyle:
        return style.model_copy(update=self.model_dump(exclude_none=True))


def check_text(op: str, text: str) -> None:
    if not text.strip():
        raise OperationError(op, "text_empty", "text must not be empty", field="text")
    if len(text) > MAX_TEXT_CHARS or text.count("\n") >= MAX_TEXT_LINES:
        raise OperationError(
            op,
            "text_too_long",
            f"text must be at most {MAX_TEXT_CHARS} characters and {MAX_TEXT_LINES} lines",
            field="text",
        )
