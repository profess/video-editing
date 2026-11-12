"""Application errors with stable codes.

Rendered as {"error": {code, message, details}} (plan §5.1).
"""

from typing import Any


class AppError(Exception):
    status_code = 400
    code = "bad_request"

    def __init__(
        self, message: str, details: dict[str, Any] | None = None, code: str | None = None
    ):
        super().__init__(message)
        self.message = message
        self.details = details or {}
        if code is not None:
            self.code = code

    def to_dict(self) -> dict[str, Any]:
        return {"error": {"code": self.code, "message": self.message, "details": self.details}}


class NotFound(AppError):
    status_code = 404
    code = "not_found"


class Conflict(AppError):
    status_code = 409
    code = "conflict"


class VersionConflict(Conflict):
    code = "version_conflict"

    def __init__(self, current_version: int):
        super().__init__(
            f"project was changed; current version is {current_version}",
            {"current_version": current_version},
        )
        self.current_version = current_version


class Unprocessable(AppError):
    status_code = 422
    code = "request_invalid"


class OperationInvalid(Unprocessable):
    code = "operation_invalid"

    def __init__(self, op_index: int, op: str, rule: str, field: str | None, message: str):
        super().__init__(
            f"operation {op_index} ({op}) rejected: {message}",
            {"op_index": op_index, "op": op, "rule": rule, "field": field},
        )


class FileTooLarge(AppError):
    status_code = 413
    code = "file_too_large"


class UnsupportedMedia(AppError):
    status_code = 415
    code = "unsupported_media"
