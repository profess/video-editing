"""Request and response models for the HTTP API (plan §5)."""

from datetime import datetime
from typing import TYPE_CHECKING, Annotated, Any, Literal

from pydantic import BaseModel, Field, create_model

import app.operations  # noqa: F401  (registers operations before the union is built)
from app.agent.results import AgentJobResult
from app.db.models import AssetRow, HistoryRow, JobRow, ProjectRow
from app.domain.document import ProjectDocument
from app.domain.footage import LayerName, LayerStatus
from app.domain.media import MediaLayerName, MediaStatus, ProxyData
from app.media.transcode import PROXY_VERSION, intermediate_size
from app.operations.registry import mutating_operations


class ProjectCreate(BaseModel):
    name: str = Field(min_length=1, max_length=200)
    width: int = 1920
    height: int = 1080
    fps: int = 60


class ProjectOut(BaseModel):
    id: str
    name: str
    version: int
    document: ProjectDocument
    created_at: datetime
    updated_at: datetime

    @classmethod
    def of(cls, row: ProjectRow) -> "ProjectOut":
        return cls(
            id=row.id,
            name=row.name,
            version=row.version,
            document=ProjectDocument.model_validate(row.document),
            created_at=row.created_at,
            updated_at=row.updated_at,
        )


class ProjectSummary(BaseModel):
    id: str
    name: str
    version: int
    updated_at: datetime


class PreviewFacts(BaseModel):
    """The compositor's AssetFacts for the editor preview (plans/07-a4-0)."""

    rate_num: int
    rate_den: int
    frame_count: int
    width: int
    height: int
    has_video: bool
    has_audio: bool


def preview_facts(row: AssetRow, proxy: ProxyData | None, version: int) -> PreviewFacts | None:
    """Facts from a ready v2 proxy, or None. The size is the intermediate's (so preview layout
    equals export layout); rate and frame count are the proxy's, which equal the
    intermediate's."""
    if proxy is None or version < PROXY_VERSION:
        return None
    if not row.has_video:
        return PreviewFacts(
            rate_num=0,
            rate_den=0,
            frame_count=0,
            width=0,
            height=0,
            has_video=False,
            has_audio=row.has_audio,
        )
    width, height = intermediate_size(row.width, row.height)
    return PreviewFacts(
        rate_num=proxy.fps_num,
        rate_den=proxy.fps_den,
        frame_count=proxy.frame_count,
        width=width,
        height=height,
        has_video=True,
        has_audio=row.has_audio,
    )


class AssetOut(BaseModel):
    id: str
    project_id: str
    original_filename: str
    size_bytes: int
    duration_ms: int
    width: int
    height: int
    fps: float
    has_audio: bool
    has_video: bool = Field(description="False for audio-only assets (they go on audio tracks).")
    created_at: datetime
    analysis: dict[LayerName, LayerStatus] = Field(
        description="Footage index status per layer (silences, transcript, shots, captions)."
    )
    media: dict[MediaLayerName, MediaStatus] = Field(
        description="Derived media status: proxy for the preview, intermediate for exports."
    )
    preview_facts: PreviewFacts | None = Field(
        description="Present once the preview proxy is ready (v2); null before."
    )

    @classmethod
    def of(
        cls,
        row: AssetRow,
        analysis: dict[LayerName, LayerStatus],
        media: dict[MediaLayerName, MediaStatus],
        proxy: tuple[ProxyData, int] | None = None,
    ) -> "AssetOut":
        return cls(
            id=row.id,
            project_id=row.project_id,
            original_filename=row.original_filename,
            size_bytes=row.size_bytes,
            duration_ms=row.duration_ms,
            width=row.width,
            height=row.height,
            fps=round(row.fps_num / row.fps_den, 3) if row.fps_den else 0.0,
            has_audio=row.has_audio,
            has_video=row.has_video,
            created_at=row.created_at,
            analysis=analysis,
            media=media,
            preview_facts=preview_facts(row, *proxy) if proxy is not None else None,
        )


class LayerIndexOut(BaseModel):
    status: LayerStatus
    error: str | None
    data: dict[str, Any] | None = Field(
        description="The layer's data in source ms when ready (see app/domain/footage.py)."
    )


class AssetIndexOut(BaseModel):
    """An asset's footage index in source time (positions in the file), per layer."""

    asset_id: str
    layers: dict[LayerName, LayerIndexOut]


class MediaRequest(BaseModel):
    layers: list[MediaLayerName] | None = Field(
        default=None, description="Layers to rebuild; default: both."
    )


class AnalyzeRequest(BaseModel):
    layers: list[LayerName] | None = Field(
        default=None, description="Layers to re-run; default: every failed or missing layer."
    )
    force: bool = Field(default=False, description="Re-run all layers.")


def _operation_union() -> Any:
    """Discriminated union of {op, params} request models, generated from the registry."""
    models = [
        create_model(
            "".join(part.title() for part in spec.name.split("_")) + "Request",
            op=(Literal[spec.name], ...),  # type: ignore[arg-type]
            params=(spec.params_model, ...),
        )
        for spec in mutating_operations()
    ]
    return Annotated[
        next(iter(models)) if len(models) == 1 else _union(models), Field(discriminator="op")
    ]


def _union(models: list[type[BaseModel]]) -> Any:
    from functools import reduce
    from operator import or_

    return reduce(or_, models)


if TYPE_CHECKING:
    OperationItem = Any
else:
    OperationItem = _operation_union()


class OperationsRequest(BaseModel):
    base_version: int
    operations: list[OperationItem]


class OperationResultOut(BaseModel):
    op: str
    created_ids: list[str]


class OperationsResponse(BaseModel):
    version: int
    document: ProjectDocument
    results: list[OperationResultOut]


class VersionedRequest(BaseModel):
    base_version: int


class DocumentResponse(BaseModel):
    version: int
    document: ProjectDocument


class HistoryEntryOut(BaseModel):
    seq: int
    actor: Literal["user", "agent"]
    agent_job_id: str | None
    operations: list[dict[str, Any]]
    created_at: datetime
    applied: bool

    @classmethod
    def of(cls, row: HistoryRow, head: int) -> "HistoryEntryOut":
        return cls(
            seq=row.seq,
            actor=row.actor,
            agent_job_id=row.agent_job_id,
            operations=row.operations,
            created_at=row.created_at,
            applied=row.seq <= head,
        )


class ReviseRef(BaseModel):
    previous_job_id: str


class AgentRequest(BaseModel):
    base_version: int
    prompt: str = Field(
        min_length=1,
        max_length=2000,
        description="The request; for a revision (`revise` set), the user's feedback.",
    )
    mode: Literal["apply", "propose"] = Field(
        default="apply",
        description="apply (Normal): save the edits right away. propose (Plan): return a "
        "proposal to review and apply with POST /jobs/{id}/apply (plan 09).",
    )
    revise: ReviseRef | None = Field(
        default=None,
        description="Revise an unapplied proposal (propose mode only; else 422 "
        "revise_not_allowed).",
    )


class ApplyProposalOut(BaseModel):
    applied_version: int


class JobAccepted(BaseModel):
    job_id: str


class JobOut(BaseModel):
    id: str
    project_id: str
    kind: Literal["agent", "export", "analyze", "media"]
    status: Literal["queued", "running", "succeeded", "failed"]
    progress: float | None
    result: AgentJobResult | dict[str, Any] | None = Field(
        union_mode="left_to_right",
        description="Agent jobs: a result with `kind` (plan 09); other jobs and agent results "
        "written before plan 09 (no `kind`): a plain object.",
    )
    error: dict[str, Any] | None
    created_at: datetime
    started_at: datetime | None
    finished_at: datetime | None

    @classmethod
    def of(cls, row: JobRow) -> "JobOut":
        return cls(
            id=row.id,
            project_id=row.project_id,
            kind=row.kind,
            status=row.status,
            progress=row.progress,
            result=row.result,
            error=row.error,
            created_at=row.created_at,
            started_at=row.started_at,
            finished_at=row.finished_at,
        )


class CapabilitiesOut(BaseModel):
    """What documents can hold (plans/07-a2 §2.7). The compositor implements exactly these."""

    track_kinds: list[str]
    overlay_item_kinds: list[str]
    properties: list[str]
    effects: list[str]
    transitions: list[str]


class UploadRulesOut(BaseModel):
    """Upload rules shown to users (plans/08). Not part of the compositor contract."""

    max_bytes: int
    extensions: list[str]
    label: str
