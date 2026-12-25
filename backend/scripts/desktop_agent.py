"""The desktop app's agent and analyzers behind this backend's interfaces (plans/12 D10 steps 4-5).

`run_agent` and `build_layers` run `editor-cli` (desktop/src/cli/AGENTS.md), so the evaluations
judge the C++ version with the same cases and checks. Build it first; `DESKTOP_CLI` overrides the
path. The transcript needs `WHISPER_CPP_MODEL` and `WHISPER_CPP_VAD_MODEL` (see .env.example).
"""

import asyncio
import datetime
import json
import os
from collections import Counter
from collections.abc import Iterable, Mapping
from dataclasses import asdict, dataclass, field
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


@dataclass
class DesktopResult(AgentResult):
    """What the desktop's agent returns beyond the web app's."""

    issues: list[dict[str, Any]] = field(default_factory=list)
    """Likely mistakes the run left behind (desktop plan 14 §4.3)."""
    reviewed: bool = False
    """The model was shown its mistakes and had one round to fix them."""


class RunLog:
    """Saves every run of an evaluation to `<eval>/runs/<start>/<case>-<run>.json`, failed ones too,
    and counts the issues they left per rule."""

    def __init__(self, eval_dir: Path) -> None:
        self.folder = eval_dir / "runs" / f"{datetime.datetime.now():%Y-%m-%d-%H%M%S}"
        self.issues: Counter[str] = Counter()
        self.runs = 0
        self.reviews = 0
        self._numbers: Counter[str] = Counter()

    def save(self, case: str, prompt: str, outcome: AgentResult | AgentFailed) -> None:
        self._numbers[case] += 1
        self.runs += 1
        run: dict[str, Any] = {"case": case, "request": prompt}
        if isinstance(outcome, AgentFailed):
            run |= {"error": {"code": outcome.code, "message": outcome.message}, **outcome.details}
        else:
            run |= {
                "reply": outcome.reply,
                "document": outcome.document.model_dump(mode="json"),
                "operations": [operation.to_dict() for operation in outcome.applied],
                "looked_at": outcome.looked_at,
                "llm_calls": outcome.llm_calls,
            }
        if isinstance(outcome, DesktopResult):
            run |= {"issues": outcome.issues, "reviewed": outcome.reviewed}
            self.reviews += outcome.reviewed
        self.issues.update(issue["rule"] for issue in run.get("issues", []))
        self.folder.mkdir(parents=True, exist_ok=True)
        path = self.folder / f"{case}-{self._numbers[case]}.json"
        path.write_text(json.dumps(run, indent=1, ensure_ascii=False), encoding="utf-8")

    def summary(self) -> Iterable[str]:
        """Lines for a report."""
        yield ""
        yield f"Issues left in {self.runs} agent runs, per rule (desktop plan 14 §4.3):"
        yield ""
        counts = [f"- `{rule}`: {count}" for rule, count in sorted(self.issues.items())]
        yield from counts or ["- none"]
        yield ""
        yield f"Review rounds: {self.reviews}."
        yield f"Runs saved in `data/eval/runs/{self.folder.name}/`."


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
    brief: str = "",
    review: bool = True,
) -> DesktopResult:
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
        "brief": brief,
        "review": review,
    }
    answer = await _run_cli(["agent"], json.dumps(request), LLM_AGENT_MODEL=llm.model)
    applied = [AppliedOperation(**operation) for operation in answer["operations"]]
    if not answer["ok"]:
        error = answer["error"]
        kept = ("operations", "looked_at", "document", "issues")
        details = {name: answer[name] for name in kept}
        raise AgentFailed(error["code"], error["message"], details)
    return DesktopResult(
        reply=answer["reply"],
        document=ProjectDocument.model_validate(answer["document"]),
        applied=applied,
        llm_calls=answer["llm_calls"],
        looked_at=answer["looked_at"],
        issues=answer["issues"],
        reviewed=answer["reviewed"],
    )


async def build_layers(path: Path) -> dict[str, Any]:
    """The file's index by the desktop app's analyzers: layer name to its data, or None."""
    answer = await _run_cli(["analyze", str(path)])
    for name, layer in answer["layers"].items():
        if layer["status"] not in ("ready", "skipped"):
            raise RuntimeError(f"{path.name}: {name} is {layer['status']}: {layer.get('error')}")
    return {name: layer.get("data") for name, layer in answer["layers"].items()}
