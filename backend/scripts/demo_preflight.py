"""Check that everything the demo needs works (plan 11 §4.1): one PASS/FAIL line per check,
exit 1 if any fails. Never prints secrets (only the model name).

Inside a one-off backend container:

    docker compose run --rm -v "$PWD/backend:/app" -v "$PWD/data:/data" backend \\
        python -m scripts.demo_preflight --project <id>
"""

import argparse
import asyncio
import os
import shutil
import sys
from collections.abc import Callable
from typing import Any

import httpx

from app.agent.llm import NRPClient
from app.config import get_settings

API_URL = os.environ.get("API_URL", "http://backend:8000")
MODEL_TIMEOUT_S = 30
MIN_FREE_BYTES = 5 * 1024**3
MEDIA_LAYERS = ("proxy", "intermediate")

Result = tuple[bool, str]


class Preflight:
    def __init__(self, project_id: str) -> None:
        self.project_id = project_id
        self.http = httpx.Client(base_url=API_URL, timeout=30)
        self._project: dict[str, Any] | None = None
        self._assets: list[dict[str, Any]] | None = None

    def get(self, path: str) -> Any:
        response = self.http.get(path)
        response.raise_for_status()
        return response.json()

    def project(self) -> dict[str, Any]:
        if self._project is None:
            self._project = self.get(f"/projects/{self.project_id}")
        return self._project

    def assets(self) -> list[dict[str, Any]]:
        if self._assets is None:
            self._assets = self.get(f"/projects/{self.project_id}/assets")
        return self._assets

    def names(self, ids: list[str]) -> str:
        by_id = {a["id"]: a["original_filename"] for a in self.assets()}
        return ", ".join(by_id.get(i, i) for i in ids)

    # --- checks ---

    def api(self) -> Result:
        status = self.http.get("/health").status_code
        return status == 200, f"GET {API_URL}/health -> {status}"

    def renderer(self) -> Result:
        url = f"{get_settings().renderer_url}/health"
        status = httpx.get(url, timeout=10).status_code
        return status == 200, f"GET {url} -> {status}"

    def model(self) -> Result:
        settings = get_settings()
        client = NRPClient(
            settings.nrp_base_url,
            settings.nrp_api_key,
            settings.llm_agent_model,
            settings.llm_request_timeout_s,
        )
        messages = [{"role": "user", "content": "Reply with the single word: ready"}]
        try:
            reply = asyncio.run(
                asyncio.wait_for(client.complete(messages), timeout=MODEL_TIMEOUT_S)
            )
        except TimeoutError:
            return False, f"{settings.llm_agent_model}: no reply within {MODEL_TIMEOUT_S} s"
        except Exception as err:
            # Only the error type: provider messages can echo request details.
            cause = err.__cause__ or err
            return False, f"{settings.llm_agent_model}: {type(cause).__name__}"
        if not (reply.content or "").strip():
            return False, f"{settings.llm_agent_model}: empty reply"
        return True, f"{settings.llm_agent_model} replied"

    def project_state(self) -> Result:
        doc = self.project()["document"]
        tracks = doc["tracks"]
        main = next(t for t in tracks if t["kind"] == "video")
        others = [t["name"] for t in tracks if t is not main and (t.get("clips") or t.get("items"))]
        if len(self.assets()) < 2:
            return False, f"{len(self.assets())} asset(s); the demo needs the talk and the B-roll"
        if len(main["clips"]) != 1:
            return False, f"main track has {len(main['clips'])} clips, expected exactly 1"
        if others:
            return False, f"other tracks are not empty: {', '.join(others)}"
        return True, f"{len(self.assets())} assets, one clip on the main track, other tracks empty"

    def media(self) -> Result:
        bad = [
            a["id"]
            for a in self.assets()
            if any(a["media"].get(k) != "ready" for k in MEDIA_LAYERS)
        ]
        if bad:
            return False, f"proxy/intermediate not ready: {self.names(bad)}"
        return True, "proxy and intermediate ready for every asset"

    def index(self) -> Result:
        bad = {
            a["original_filename"]: [
                f"{k} {v}" for k, v in a["analysis"].items() if v not in ("ready", "skipped")
            ]
            for a in self.assets()
        }
        bad = {k: v for k, v in bad.items() if v}
        if bad:
            return False, "; ".join(f"{k}: {', '.join(v)}" for k, v in bad.items())
        return True, "every analysis layer ready or skipped"

    def transcript(self) -> Result:
        main = next(t for t in self.project()["document"]["tracks"] if t["kind"] == "video")
        if not main["clips"]:
            return False, "no clip on the main track"
        asset_id = main["clips"][0]["asset_id"]
        layer = self.get(f"/assets/{asset_id}/index")["layers"].get("transcript") or {}
        sentences = (layer.get("data") or {}).get("sentences", [])
        spoken = [s for s in sentences if s.get("text", "").strip()]
        name = self.names([asset_id])
        if not spoken:
            return False, f"{name}: transcript is {layer.get('status', 'missing')} with no text"
        return True, f"{name}: {len(spoken)} sentence(s) transcribed"

    def disk(self) -> Result:
        data_dir = get_settings().data_dir
        free = shutil.disk_usage(data_dir).free
        ok = free >= MIN_FREE_BYTES
        return ok, f"{free / 1024**3:.1f} GiB free in {data_dir} (need 5 GiB)"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", required=True, help="the demo project's id")
    args = parser.parse_args()
    preflight = Preflight(args.project)
    checks: list[tuple[str, Callable[[], Result]]] = [
        ("API", preflight.api),
        ("Renderer", preflight.renderer),
        ("Model", preflight.model),
        ("Project", preflight.project_state),
        ("Media", preflight.media),
        ("Index", preflight.index),
        ("Transcript", preflight.transcript),
        ("Disk", preflight.disk),
    ]
    failures = 0
    for name, check in checks:
        try:
            ok, reason = check()
        except Exception as err:  # any error is a FAIL with its reason, never a traceback
            ok, reason = False, f"{type(err).__name__}: {err}"
        failures += not ok
        print(f"{'PASS' if ok else 'FAIL'}  {name:<10} {reason}", flush=True)
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
