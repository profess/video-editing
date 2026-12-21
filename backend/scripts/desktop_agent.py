"""The desktop app's agent and analyzers behind this backend's interfaces (plans/12 D10 steps 4-5).

`run_agent` and `build_layers` run `editor-cli` (desktop/src/cli/AGENTS.md), so the evaluations
judge the C++ version with the same cases and checks. Build it first; `DESKTOP_CLI` overrides the
path. The transcript needs `WHISPER_CPP_MODEL` and `WHISPER_CPP_VAD_MODEL` (see .env.example).
"""

import asyncio
import json
import os
from collections.abc import Mapping
from dataclasses import asdict
from pathlib import Path
from typing import Any

from app.agent.llm import LLMClient, NRPClient
from app.agent.loop import AgentFailed, AgentMode, AgentResult
from app.agent.perception import PerceptionContext
from app.config import get_settings
from app.domain.document import ProjectDocument
from app.domain.footage import FootageIndex
from app.domain.types import AssetId
from app.operations import EditContext
from app.services.edits import AppliedOperation

DEFAULT_CLI = Path(__file__).resolve().parents[2] / "desktop/build/debug/editor-cli"


def layers_json(index: FootageIndex) -> dict[str, Any]:
    """An index as the desktop app stores it: captions are a layer of their own."""
    shots = index.shots
    data = {
        "silences": index.silences and index.silences.model_dump(),
        "transcript": index.transcript and index.transcript.model_dump(),
        "shots": None
        if shots is None
        else {"items": [shot.model_dump(exclude={"caption"}) for shot in shots]},
        "captions": None if shots is None else {"captions": [shot.caption for shot in shots]},
    }
    return {name: {"status": index.status[name], "data": data[name]} for name in data}  # type: ignore[index]


async def _run_cli(arguments: list[str], request: str = "", **env: str) -> dict[str, Any]:
    settings = get_settings()
    process = await asyncio.create_subprocess_exec(
        os.environ.get("DESKTOP_CLI", str(DEFAULT_CLI)),
        *arguments,
        stdin=asyncio.subprocess.PIPE,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE,
        env={
            **os.environ,
            "NRP_BASE_URL": settings.nrp_base_url,
            "NRP_API_KEY": settings.nrp_api_key,
            "LLM_VISION_MODEL": settings.llm_vision_model,
            **env,
        },
    )
    stdout, stderr = await process.communicate(request.encode())
    if process.returncode != 0:
        raise RuntimeError(f"editor-cli failed: {stderr.decode(errors='replace').strip()}")
    answer: dict[str, Any] = json.loads(stdout)
    return answer


async def run_agent(
    prompt: str,
    doc: ProjectDocument,
    ctx: EditContext,
    llm: LLMClient,
    *,
    perception: PerceptionContext | None = None,
    max_llm_calls: int = 16,
    timeout_s: float = 300.0,
    mode: AgentMode = "apply",
) -> AgentResult:
    """Drop-in for `app.agent.loop.run_agent`. Uses only the model name of `llm`; frames must come
    from a source with `paths` (asset id to file)."""
    assert isinstance(llm, NRPClient)
    perception = perception or PerceptionContext()
    paths: Mapping[AssetId, Path] | None = getattr(perception.frames, "paths", None)
    request = {
        "prompt": prompt,
        "document": doc.model_dump(mode="json"),
        "assets": [asdict(asset) for asset in ctx.assets.values()],
        "footage": {key: layers_json(index) for key, index in perception.indexes.items()},
        "media": paths and {key: str(path) for key, path in paths.items()},
        "mode": mode,
        "max_llm_calls": max_llm_calls,
        "max_view_calls": perception.view_calls_left,
        "timeout_s": timeout_s,
    }
    answer = await _run_cli(["agent"], json.dumps(request), LLM_AGENT_MODEL=llm.model)
    applied = [AppliedOperation(**operation) for operation in answer["operations"]]
    if not answer["ok"]:
        error = answer["error"]
        details = {"operations": answer["operations"], "looked_at": answer["looked_at"]}
        raise AgentFailed(error["code"], error["message"], details)
    return AgentResult(
        reply=answer["reply"],
        document=ProjectDocument.model_validate(answer["document"]),
        applied=applied,
        llm_calls=answer["llm_calls"],
        looked_at=answer["looked_at"],
    )


async def build_layers(path: Path) -> dict[str, Any]:
    """The file's index by the desktop app's analyzers: layer name to its data, or None."""
    answer = await _run_cli(["analyze", str(path)])
    for name, layer in answer["layers"].items():
        if layer["status"] not in ("ready", "skipped"):
            raise RuntimeError(f"{path.name}: {name} is {layer['status']}: {layer.get('error')}")
    return {name: layer.get("data") for name, layer in answer["layers"].items()}
