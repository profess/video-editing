"""Runs the app's agent and analyzers for the evaluations, through `editor-cli`
(src/cli/AGENTS.md).

Build it first (preset `debug`); `DESKTOP_CLI` overrides the path. The transcript needs
`WHISPER_CPP_MODEL` and `WHISPER_CPP_VAD_MODEL` (see .env.example).
"""

import asyncio
import datetime
import json
import os
import statistics
from collections import Counter
from collections.abc import Collection, Iterable, Mapping
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Any, Literal

from evals.support.document import AssetInfo, ProjectDocument
from evals.support.footage import FootageIndex
from evals.support.settings import REPO, get_settings
from evals.support.types import AssetId

DEFAULT_CLI = REPO / "build/debug/editor-cli"

AgentMode = Literal["apply", "propose"]


class AgentFailed(Exception):
    """The run ended without a result, for example at its time limit."""

    def __init__(self, code: str, message: str, details: dict[str, Any]) -> None:
        super().__init__(message)
        self.code = code
        self.message = message
        self.details = details


@dataclass
class AgentResult:
    reply: str
    document: ProjectDocument
    operations: list[dict[str, Any]]
    """Each `{op, params, created_ids}`."""
    llm_calls: int
    usage: dict[str, Any]
    """Tokens: `sent`, of these `cached`, `written`, and whether they are `estimated`."""
    looked_at: list[dict[str, Any]]
    """Perception calls made (tool name and arguments)."""
    issues: list[dict[str, Any]]
    """Likely mistakes the run left behind (plan 14 §4.3)."""
    reviewed: bool
    """The model was shown its mistakes and had one round to fix them."""


@dataclass(frozen=True)
class Footage:
    """What the agent may know about the media during a run."""

    indexes: Mapping[AssetId, FootageIndex] = field(default_factory=dict)
    media: Mapping[AssetId, Path] | None = None
    """Asset id to file, for looking at frames; None without vision."""
    view_calls: int = 0


class RunLog:
    """Saves every run of an evaluation to `<eval>/runs/<start>/<case>-<run>.json`, failed ones too,
    and counts the issues they left per rule."""

    def __init__(self, eval_dir: Path) -> None:
        self.folder = eval_dir / "runs" / f"{datetime.datetime.now():%Y-%m-%d-%H%M%S}"
        self.issues: Counter[str] = Counter()
        self.usages: list[dict[str, Any]] = []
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
                "operations": outcome.operations,
                "looked_at": outcome.looked_at,
                "llm_calls": outcome.llm_calls,
                "usage": outcome.usage,
                "issues": outcome.issues,
                "reviewed": outcome.reviewed,
            }
            self.reviews += outcome.reviewed
        self.issues.update(issue["rule"] for issue in run.get("issues", []))
        self.usages.append(run["usage"])
        self.folder.mkdir(parents=True, exist_ok=True)
        path = self.folder / f"{case}-{self._numbers[case]}.json"
        path.write_text(json.dumps(run, indent=1, ensure_ascii=False), encoding="utf-8")

    def summary(self) -> Iterable[str]:
        """Lines for a report."""
        yield ""
        yield f"Issues left in {self.runs} agent runs, per rule (plan 14 §4.3):"
        yield ""
        counts = [f"- `{rule}`: {count}" for rule, count in sorted(self.issues.items())]
        yield from counts or ["- none"]
        yield ""
        yield f"Review rounds: {self.reviews}."
        if self.usages:
            sent, cached, written = (
                statistics.median(usage[name] for usage in self.usages)
                for name in ("sent", "cached", "written")
            )
            yield (
                f"Tokens per run, median: {sent:,.0f} sent ({cached:,.0f} cached), "
                f"{written:,.0f} written."
            )
        yield f"Runs saved in `data/eval/runs/{self.folder.name}/`."


def layers_json(index: FootageIndex) -> dict[str, Any]:
    """An index as the app stores it: captions are a layer of their own."""
    shots = index.shots
    data = {
        "silences": index.silences and index.silences.model_dump(),
        "transcript": index.transcript and index.transcript.model_dump(),
        "shots": None
        if shots is None
        else {"items": [shot.model_dump(exclude={"caption"}) for shot in shots]},
        "captions": None if shots is None else {"captions": [shot.caption for shot in shots]},
    }
    data |= {name: index.measured.get(name) for name in ("loudness", "motion", "beats", "faces")}  # type: ignore[call-overload]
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
    assets: Mapping[AssetId, AssetInfo],
    model: str,
    *,
    footage: Footage | None = None,
    max_llm_calls: int = 16,
    timeout_s: float = 300.0,
    mode: AgentMode = "apply",
    brief: str = "",
    review: bool = True,
) -> AgentResult:
    """One run of the app's agent. Raises AgentFailed if it ends without a result."""
    footage = footage or Footage()
    media = None
    if footage.media is not None:
        media = {key: str(path) for key, path in footage.media.items()}
    request = {
        "prompt": prompt,
        "document": doc.model_dump(mode="json"),
        "assets": [asdict(asset) for asset in assets.values()],
        "footage": {key: layers_json(index) for key, index in footage.indexes.items()},
        "media": media,
        "mode": mode,
        "max_llm_calls": max_llm_calls,
        "max_view_calls": footage.view_calls,
        "timeout_s": timeout_s,
        "brief": brief,
        "review": review,
    }
    answer = await _run_cli(["agent"], json.dumps(request), LLM_AGENT_MODEL=model)
    if not answer["ok"]:
        error = answer["error"]
        kept = ("operations", "looked_at", "document", "issues", "usage")
        raise AgentFailed(error["code"], error["message"], {name: answer[name] for name in kept})
    return AgentResult(
        reply=answer["reply"],
        document=ProjectDocument.model_validate(answer["document"]),
        operations=answer["operations"],
        llm_calls=answer["llm_calls"],
        usage=answer["usage"],
        looked_at=answer["looked_at"],
        issues=answer["issues"],
        reviewed=answer["reviewed"],
    )


async def build_layers(path: Path, without: Collection[str] = ()) -> dict[str, Any]:
    """The file's index by the app's analyzers: layer name to its data, or None. Layers in `without`
    are left out, for example if there is no model for them."""
    without_key = {"NRP_API_KEY": ""} if "captions" in without else {}
    answer = await _run_cli(["analyze", str(path)], **without_key)
    layers = {name: layer for name, layer in answer["layers"].items() if name not in without}
    for name, layer in layers.items():
        if layer["status"] not in ("ready", "skipped"):
            raise RuntimeError(f"{path.name}: {name} is {layer['status']}: {layer.get('error')}")
    return {name: layer.get("data") for name, layer in layers.items()}
