"""Exception handlers: every error response is {"error": {code, message, details}} (plan §5.1)."""

from typing import Any

from fastapi import FastAPI, Request
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse
from starlette.exceptions import HTTPException as StarletteHTTPException

from app.errors import AppError


def _body(code: str, message: str, details: dict[str, Any] | None = None) -> dict[str, Any]:
    return {"error": {"code": code, "message": message, "details": details or {}}}


def _validation_response(exc: RequestValidationError) -> JSONResponse:
    errors = exc.errors()
    first = errors[0] if errors else {"loc": (), "msg": "invalid request", "type": ""}
    loc = list(first.get("loc", ()))
    # body.operations.<index>... -> report it like an operation rejection.
    if len(loc) >= 3 and loc[0] == "body" and loc[1] == "operations" and isinstance(loc[2], int):
        index = loc[2]
        rest = [str(p) for p in loc[3:]]
        unknown = first.get("type") in ("union_tag_invalid", "union_tag_not_found")
        op = rest[0] if rest and not unknown else None
        field = ".".join(rest[2:]) if len(rest) > 2 and rest[1] == "params" else None
        details = {
            "op_index": index,
            "op": op,
            "rule": "unknown_operation" if unknown else "params_invalid",
            "field": field,
        }
        return JSONResponse(
            status_code=422,
            content=_body(
                "operation_invalid", f"operation {index} rejected: {first['msg']}", details
            ),
        )
    return JSONResponse(
        status_code=422,
        content=_body(
            "request_invalid",
            str(first.get("msg", "invalid request")),
            {"errors": [{"loc": list(e.get("loc", ())), "msg": e.get("msg")} for e in errors]},
        ),
    )


def install_error_handlers(app: FastAPI) -> None:
    @app.exception_handler(AppError)
    async def app_error(_: Request, exc: AppError) -> JSONResponse:
        return JSONResponse(status_code=exc.status_code, content=exc.to_dict())

    @app.exception_handler(RequestValidationError)
    async def validation_error(_: Request, exc: RequestValidationError) -> JSONResponse:
        return _validation_response(exc)

    @app.exception_handler(StarletteHTTPException)
    async def http_error(_: Request, exc: StarletteHTTPException) -> JSONResponse:
        code = {404: "not_found", 405: "method_not_allowed"}.get(exc.status_code, "http_error")
        return JSONResponse(status_code=exc.status_code, content=_body(code, str(exc.detail)))
