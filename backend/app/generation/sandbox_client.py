"""Calls the sandbox container (plans/06). The backend never executes generated code itself."""

import httpx

from app.config import settings


class SandboxError(Exception):
    pass


async def run_reference(code: str, inputs: list[str]) -> list[dict]:
    """[{"output": str} | {"error": str}] per input. Raises SandboxError if the code was rejected outright."""
    async with httpx.AsyncClient(timeout=httpx.Timeout(10.0 * len(inputs) + 10)) as client:
        try:
            res = await client.post(f"{settings.sandbox_url}/run", json={"code": code, "inputs": inputs})
        except httpx.HTTPError as e:
            raise SandboxError(f"sandbox unreachable: {type(e).__name__}") from e
    body = res.json()
    if res.status_code != 200:
        raise SandboxError(body.get("error", f"sandbox status {res.status_code}"))
    return body["results"]
