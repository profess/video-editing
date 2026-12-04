"""Client for the renderer service (plans/07-a2 §2.5): start a render, read its status, cancel.

`HttpRendererClient` talks HTTP; tests use a fake with the same protocol.
"""

import contextlib
from dataclasses import dataclass
from typing import Any, Literal, Protocol

import httpx


class RendererBusy(Exception):
    """The renderer is already rendering (one render at a time)."""


class RendererUnavailable(Exception):
    """The renderer could not be reached."""


class RenderNotFound(Exception):
    """The renderer doesn't know this render (e.g. it restarted)."""


class RenderRejected(Exception):
    """The renderer refused the request (400): a bug in the payload or a limit."""

    def __init__(self, code: str, message: str) -> None:
        super().__init__(message)
        self.code = code
        self.message = message


@dataclass(frozen=True)
class RenderStatus:
    status: Literal["running", "succeeded", "failed"]
    progress: float
    error_code: str | None = None
    error_message: str | None = None
    stats: dict[str, Any] | None = None


class RendererClient(Protocol):
    async def start(self, payload: dict[str, Any]) -> str: ...

    async def status(self, render_id: str) -> RenderStatus: ...

    async def cancel(self, render_id: str) -> None: ...


class HttpRendererClient:
    def __init__(self, base_url: str, timeout_s: float = 10.0) -> None:
        self.base_url = base_url.rstrip("/")
        self.timeout = httpx.Timeout(timeout_s)

    async def _request(self, method: str, path: str, **kwargs: Any) -> httpx.Response:
        try:
            async with httpx.AsyncClient(timeout=self.timeout) as client:
                return await client.request(method, f"{self.base_url}{path}", **kwargs)
        except httpx.HTTPError as err:
            raise RendererUnavailable(str(err) or type(err).__name__) from err

    async def start(self, payload: dict[str, Any]) -> str:
        response = await self._request("POST", "/renders", json=payload)
        if response.status_code == 409:
            raise RendererBusy()
        if response.status_code == 400:
            error = response.json().get("error", {})
            raise RenderRejected(error.get("code", "invalid_request"), error.get("message", ""))
        if response.status_code != 202:
            raise RendererUnavailable(f"renderer answered {response.status_code}")
        render_id: str = response.json()["render_id"]
        return render_id

    async def status(self, render_id: str) -> RenderStatus:
        response = await self._request("GET", f"/renders/{render_id}")
        if response.status_code == 404:
            raise RenderNotFound(render_id)
        if response.status_code != 200:
            raise RendererUnavailable(f"renderer answered {response.status_code}")
        body = response.json()
        error = body.get("error") or {}
        return RenderStatus(
            status=body["status"],
            progress=float(body.get("progress", 0)),
            error_code=error.get("code"),
            error_message=error.get("message"),
            stats=body.get("stats"),
        )

    async def cancel(self, render_id: str) -> None:
        with contextlib.suppress(RendererUnavailable):  # best effort
            await self._request("DELETE", f"/renders/{render_id}")
