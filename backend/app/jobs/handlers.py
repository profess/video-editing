"""Job handlers: agent (plan 01 §6.1), export (plan 01 §8.2), analyze (plan 03 §4.4),
media (plan 07-a3 §4.3)."""

import asyncio
import json
import logging
import tempfile
import time
from collections.abc import Callable
from contextlib import AsyncExitStack
from pathlib import Path
from typing import TYPE_CHECKING, Any

from sqlalchemy.ext.asyncio import AsyncSession

from app.agent.loop import AgentFailed, AgentMode, AgentResult, run_agent
from app.agent.perception import PerceptionContext
from app.agent.results import (
    MAX_PROPOSAL_BYTES,
    PROPOSAL_FORMAT,
    AgentOperationOut,
    AppliedAgentResult,
    Proposal,
    ProposalAgentResult,
)
from app.agent.revise_context import build_revise_prompt
from app.domain.document import ProjectDocument
from app.domain.footage import LayerName, ShotsData
from app.domain.types import AssetId, Ms, new_uuid
from app.errors import NotFound, OperationInvalid, VersionConflict
from app.jobs.runner import Handler, JobContext, JobFailed, JobOutcome, get_job
from app.media.analysis import captions, shots, silences, transcript
from app.media.analysis.base import AnalysisAsset, AnalysisError, LayerOutcome
from app.media.ffmpeg import FfmpegError
from app.media.frames import FfmpegFrameSource
from app.media.probe import probe
from app.media.transcode import VERSIONS as MEDIA_VERSIONS
from app.media.transcode import MediaAsset, NotEnoughSpace, build_layer
from app.operations import EditContext
from app.render.client import (
    RendererBusy,
    RendererUnavailable,
    RenderNotFound,
    RenderRejected,
)
from app.render.compiler import RenderError, compile_export
from app.render.payload import assets_for_export, render_payload
from app.render.runner import FfmpegFailed, run_ffmpeg
from app.services import analysis, media
from app.services.edits import OperationRequest, apply_group
from app.services.projects import (
    document_of,
    get_asset,
    get_project,
    list_assets,
    load_asset_infos,
)

if TYPE_CHECKING:
    from app.deps import AppDeps

log = logging.getLogger(__name__)


def make_handlers(deps_ref: Callable[[], "AppDeps"]) -> dict[str, Handler]:
    """Handlers look up dependencies lazily, so the runner can be built before AppDeps."""

    async def agent(ctx: JobContext) -> JobOutcome:
        return await run_agent_job(deps_ref(), ctx)

    async def export(ctx: JobContext) -> JobOutcome:
        return await run_export_job(deps_ref(), ctx)

    async def analyze(ctx: JobContext) -> JobOutcome:
        return await run_analyze_job(deps_ref(), ctx)

    async def media_job(ctx: JobContext) -> JobOutcome:
        return await run_media_job(deps_ref(), ctx)

    return {"agent": agent, "export": export, "analyze": analyze, "media": media_job}


async def run_agent_job(deps: "AppDeps", ctx: JobContext) -> JobOutcome:
    """Normal mode (`apply`, also inputs without `mode`) saves the edits as one undo group; Plan
    mode (`propose`, plan 09 §4.1) saves nothing and returns a proposal for review."""
    base_version = int(ctx.input["base_version"])
    mode: AgentMode = "propose" if ctx.input.get("mode") == "propose" else "apply"
    async with deps.session_factory() as session:
        row = await get_project(session, ctx.project_id)
        if mode == "apply" and row.version != base_version:
            raise JobFailed(
                "version_conflict",
                f"project changed before the agent started; current version is {row.version}",
                {"current_version": row.version},
            )
        # Plan mode starts from the latest saved document, whatever the submit-time version.
        loaded_version = row.version
        doc = document_of(row)
        asset_rows = await list_assets(session, ctx.project_id)
        assets = await load_asset_infos(session, ctx.project_id)
        indexes = await analysis.load_indexes(session, asset_rows)
        prompt = await _agent_prompt(session, ctx.input, loaded_version)

    vision = deps.settings.llm_agent_vision  # a text-only model must never get frames (plan 06)
    perception = PerceptionContext(
        indexes=indexes,
        frames=FfmpegFrameSource(
            deps.storage,
            {AssetId(a.id): a.original_key for a in asset_rows},
            deps.settings.ffmpeg_bin,
        )
        if vision
        else None,
        view_calls_left=deps.settings.agent_max_view_calls if vision else 0,
    )
    try:
        result = await run_agent(
            prompt,
            doc,
            EditContext(assets=assets, new_id=new_uuid),
            deps.llm,
            perception=perception,
            max_llm_calls=deps.settings.agent_max_llm_calls,
            timeout_s=deps.settings.agent_timeout_s,
            mode=mode,
        )
    except AgentFailed as err:
        raise JobFailed(err.code, err.message, err.details) from err

    if mode == "propose":
        return JobOutcome(proposal_result(result, doc, loaded_version).model_dump(mode="json"))

    version = base_version
    if result.applied:
        # Replay the ids the agent saw, so the saved document equals the agent's (plan P9).
        ids = iter([i for applied in result.applied for i in applied.created_ids])
        try:
            async with deps.session_factory() as session:
                outcome = await apply_group(
                    session,
                    ctx.project_id,
                    base_version,
                    [OperationRequest(a.op, a.params) for a in result.applied],
                    actor="agent",
                    agent_job_id=ctx.job_id,
                    new_id=lambda: next(ids),
                )
        except VersionConflict as err:
            raise JobFailed(
                "version_conflict",
                "the project was edited while the agent was working; nothing was saved",
                {
                    "current_version": err.current_version,
                    "operations": [a.to_dict() for a in result.applied],
                },
            ) from err
        except OperationInvalid as err:
            raise JobFailed(
                "internal_error", f"replaying agent edits failed: {err.message}", err.details
            ) from err
        version = outcome.version
    applied_result = AppliedAgentResult(
        reply=result.reply,
        operations=[AgentOperationOut(**a.to_dict()) for a in result.applied],
        version=version,
        llm_calls=result.llm_calls,
        looked_at=result.looked_at,
    )
    return JobOutcome(applied_result.model_dump(mode="json"))


def proposal_result(
    result: AgentResult, before: ProjectDocument, base_version: int
) -> ProposalAgentResult:
    """A Plan job's result: no `version`, nothing saved. `proposal` is null without edits.
    Fails the job with `proposal_too_large` above MAX_PROPOSAL_BYTES (plan 09 §4.1)."""
    proposal = None
    if result.applied:
        proposal = Proposal(
            format=PROPOSAL_FORMAT,
            base_version=base_version,
            operations=[AgentOperationOut(**a.to_dict()) for a in result.applied],
            document_before=before,
            document_after=result.document,
        )
        size = len(json.dumps(proposal.model_dump(mode="json")).encode("utf-8"))
        if size > MAX_PROPOSAL_BYTES:
            raise JobFailed(
                "proposal_too_large",
                f"the proposal is too large to review ({size} bytes); nothing was saved",
                {"size_bytes": size, "max_bytes": MAX_PROPOSAL_BYTES},
            )
    return ProposalAgentResult(
        reply=result.reply,
        llm_calls=result.llm_calls,
        looked_at=result.looked_at,
        proposal=proposal,
    )


async def _agent_prompt(session: AsyncSession, job_input: dict[str, Any], base_version: int) -> str:
    """The user prompt: as typed, or for a Revise job (plan 09 §4.4) built from the stored
    chain and the previous proposal's reply and operations."""
    previous_job_id = job_input.get("previous_job_id")
    if not previous_job_id:
        return str(job_input["prompt"])
    previous = await get_job(session, previous_job_id)
    raw = previous.result or {}
    proposal = raw.get("proposal") or {}
    return build_revise_prompt(
        root_prompt=str(job_input["root_prompt"]),
        feedback_history=list(job_input.get("feedback_history", [])),
        previous_reply=str(raw.get("reply", "")),
        previous_operations=list(proposal.get("operations", [])),
        stale=proposal.get("base_version") != base_version,
    )


async def run_export_job(deps: "AppDeps", ctx: JobContext) -> JobOutcome:
    doc = ProjectDocument.model_validate(ctx.input["document"])
    if deps.settings.export_renderer == "compositor":
        return await _export_with_compositor(deps, ctx, doc)
    async with deps.session_factory() as session:
        assets = await load_asset_infos(session, ctx.project_id)
        keys = {row.id: row.original_key for row in await list_assets(session, ctx.project_id)}

    output_key = f"exports/{ctx.job_id}.mp4"
    async with AsyncExitStack() as stack:
        inputs: dict[str, str] = {}
        for clip in doc.main_track.clips:
            if clip.asset_id in inputs:
                continue
            key = keys.get(clip.asset_id)
            try:
                if key is None:
                    raise FileNotFoundError(clip.asset_id)
                path = await stack.enter_async_context(deps.storage.local_path(key))
            except FileNotFoundError as err:
                raise JobFailed("asset_missing", f"asset {clip.asset_id} is missing") from err
            inputs[clip.asset_id] = str(path)

        output_path = await stack.enter_async_context(deps.storage.new_local_file(output_key))
        text_dir = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix="render-")))
        try:
            plan = compile_export(
                doc,
                assets,
                inputs,  # type: ignore[arg-type]
                output=str(output_path),
                text_dir=str(text_dir),
                font_file=str(deps.settings.font_file),
            )
            await run_ffmpeg(plan, text_dir, deps.settings.ffmpeg_bin, ctx.report_progress)
        except RenderError as err:
            raise JobFailed("render_invalid", str(err)) from err
        except FfmpegFailed as err:
            raise JobFailed(
                "ffmpeg_failed", f"ffmpeg exited with {err.returncode}", {"stderr": err.stderr_tail}
            ) from err
        info = await probe(output_path, deps.settings.ffprobe_bin)
        size = output_path.stat().st_size

    return JobOutcome(
        {
            "duration_ms": info.duration_ms,
            "size_bytes": size,
            "width": info.width,
            "height": info.height,
            "fps": round(info.fps_num / info.fps_den, 3),
        },
        output_key=output_key,
    )


ANALYZER_VERSIONS: dict[LayerName, int] = {
    "silences": silences.VERSION,
    "transcript": transcript.VERSION,
    "shots": shots.VERSION,
    "captions": captions.VERSION,
}


def _public_error(err: Exception, path: Path) -> str:
    """A short, user-visible failure reason without file system paths."""
    text = str(err) or type(err).__name__
    if not isinstance(err, AnalysisError | FfmpegError | NotEnoughSpace):
        text = f"{type(err).__name__}: {text}"
    return text.replace(str(path), "<file>")


async def _run_layer(deps: "AppDeps", layer: LayerName, asset: AnalysisAsset) -> LayerOutcome:
    ffmpeg = deps.settings.ffmpeg_bin
    if layer == "silences":
        return await silences.detect_silences(ffmpeg, asset)
    if layer == "transcript":
        return await transcript.transcribe_asset(ffmpeg, deps.transcriber, asset)
    if layer == "shots":
        return await shots.detect_shots(ffmpeg, asset)
    shots_data: ShotsData | None = await analysis.load_layer_data(
        deps.session_factory, asset.asset_id, "shots", ShotsData
    )
    if shots_data is None:
        return LayerOutcome.skipped("shots not available")
    return await captions.caption_shots(
        ffmpeg,
        deps.vision_llm,
        asset,
        shots_data.items,
        deps.settings.caption_concurrency,
        deps.settings.caption_max_shots,
    )


async def run_analyze_job(deps: "AppDeps", ctx: JobContext) -> JobOutcome:
    """Run the requested index layers in order; one layer failing doesn't stop the others."""
    asset_id: str = ctx.input["asset_id"]
    layers = analysis.ordered(ctx.input.get("layers", []))
    async with deps.session_factory() as session:
        try:
            row = await get_asset(session, asset_id)
        except NotFound as err:
            raise JobFailed("asset_missing", f"asset {asset_id} no longer exists") from err
        key, duration_ms, has_audio = row.original_key, row.duration_ms, row.has_audio
        has_video = row.has_video

    results: dict[str, str] = {}
    failures: list[str] = []
    try:
        async with deps.storage.local_path(key) as path:
            asset = AnalysisAsset(AssetId(asset_id), path, Ms(duration_ms), has_audio)
            for done, layer in enumerate(layers):
                await analysis.set_layer(deps.session_factory, asset_id, layer, "running")
                try:
                    outcome = (
                        LayerOutcome.skipped("no video")
                        if not has_video and layer in ("shots", "captions")
                        else await _run_layer(deps, layer, asset)
                    )
                except Exception as err:  # any analyzer failure fails only this layer
                    log.warning("analysis %s of %s failed", layer, asset_id, exc_info=True)
                    message = _public_error(err, path)
                    await analysis.set_layer(
                        deps.session_factory, asset_id, layer, "failed", error=message
                    )
                    results[layer] = "failed"
                    failures.append(f"{layer} failed: {message}")
                else:
                    await analysis.set_layer(
                        deps.session_factory,
                        asset_id,
                        layer,
                        outcome.status,
                        data=outcome.data,
                        error=outcome.reason,
                        version=ANALYZER_VERSIONS[layer],
                    )
                    results[layer] = outcome.status
                await ctx.report_progress((done + 1) / len(layers))
    except FileNotFoundError as err:
        for layer in layers:
            if layer not in results:
                await analysis.set_layer(
                    deps.session_factory, asset_id, layer, "failed", error="the file is missing"
                )
        raise JobFailed("asset_missing", "the asset file is missing") from err

    if failures:
        raise JobFailed("analysis_failed", "; ".join(failures)[:1000], {"layers": results})
    return JobOutcome({"asset_id": asset_id, "layers": results})


async def run_media_job(deps: "AppDeps", ctx: JobContext) -> JobOutcome:
    """Build the requested derived media layers in order; one failing doesn't stop the other."""
    asset_id: str = ctx.input["asset_id"]
    layers = media.ordered(ctx.input.get("layers", []))
    async with deps.session_factory() as session:
        try:
            row = await get_asset(session, asset_id)
        except NotFound as err:
            raise JobFailed("asset_missing", f"asset {asset_id} no longer exists") from err
        key = row.original_key
        facts = (row.width, row.height, row.fps_num, row.fps_den, row.has_audio, row.has_video)

    results: dict[str, str] = {}
    failures: list[str] = []
    try:
        async with deps.storage.local_path(key) as path:
            asset = MediaAsset(asset_id, path, *facts)
            for done, layer in enumerate(layers):
                await media.set_media(deps.session_factory, asset_id, layer, "running")
                try:
                    data = await build_layer(
                        layer,
                        asset,
                        deps.storage,
                        ffmpeg_bin=deps.settings.ffmpeg_bin,
                        ffprobe_bin=deps.settings.ffprobe_bin,
                        min_free_bytes=deps.settings.media_min_free_bytes,
                    )
                except Exception as err:  # a failing layer fails alone
                    log.warning("media %s of %s failed", layer, asset_id, exc_info=True)
                    message = _public_error(err, path).replace(
                        str(deps.settings.data_dir.resolve()), "<data>"
                    )
                    await media.set_media(
                        deps.session_factory, asset_id, layer, "failed", error=message
                    )
                    results[layer] = "failed"
                    failures.append(f"{layer} failed: {message}")
                else:
                    await media.set_media(
                        deps.session_factory,
                        asset_id,
                        layer,
                        "ready",
                        data=data,
                        version=MEDIA_VERSIONS[layer],
                    )
                    results[layer] = "ready"
                await ctx.report_progress((done + 1) / len(layers))
    except FileNotFoundError as err:
        for layer in layers:
            if layer not in results:
                await media.set_media(
                    deps.session_factory, asset_id, layer, "failed", error="the file is missing"
                )
        raise JobFailed("asset_missing", "the asset file is missing") from err

    if failures:
        raise JobFailed("media_failed", "; ".join(failures)[:1000], {"layers": results})
    return JobOutcome({"asset_id": asset_id, "layers": results})


async def _export_with_compositor(
    deps: "AppDeps", ctx: JobContext, doc: ProjectDocument
) -> JobOutcome:
    """Export through the renderer service (plans/07-a2 §2.6)."""
    settings = deps.settings
    if doc.duration_ms > settings.render_max_duration_ms:
        raise JobFailed(
            "too_long_for_compositor",
            f"the new renderer exports at most {settings.render_max_duration_ms // 60000} "
            "minutes for now",
        )
    async with deps.session_factory() as session:
        assets = await load_asset_infos(session, ctx.project_id)
        used = sorted(assets_for_export(doc))
        intermediates = {a: await media.load_media(session, a, "intermediate") for a in used}
        statuses = await media.media_statuses(session, used)
    failed = [a for a in used if statuses[a]["intermediate"] == "failed"]
    if failed:
        raise JobFailed(
            "media_failed",
            f"{len(failed)} file(s) could not be prepared for export",
            {"assets": failed},
        )
    waiting = [a for a in used if intermediates[a] is None]
    if waiting:
        raise JobFailed(
            "media_not_ready",
            f"{len(waiting)} file(s) are still being prepared for export; try again in a moment",
            {"assets": waiting},
        )
    payload = render_payload(doc, intermediates, assets, settings.backend_internal_url, ctx.job_id)

    renderer = deps.renderer
    deadline = time.monotonic() + settings.render_busy_wait_s
    while True:
        try:
            render_id = await renderer.start(payload)
            break
        except RendererBusy as err:
            if time.monotonic() >= deadline:
                raise JobFailed(
                    "renderer_busy", "the renderer is busy with another export"
                ) from err
            await asyncio.sleep(min(2.0, settings.render_busy_wait_s))
        except RendererUnavailable as err:
            raise JobFailed("renderer_unavailable", f"the renderer is unreachable: {err}") from err
        except RenderRejected as err:
            raise JobFailed("render_failed", err.message, {"code": err.code}) from err

    timeout_s = 300 + 4 * doc.duration_ms / 1000
    started = time.monotonic()
    unreachable = 0
    try:
        while True:
            await asyncio.sleep(settings.render_poll_interval_s)
            if time.monotonic() - started > timeout_s:
                await renderer.cancel(render_id)
                raise JobFailed("render_timeout", f"the render took longer than {timeout_s:.0f} s")
            try:
                status = await renderer.status(render_id)
            except RenderNotFound as err:
                raise JobFailed(
                    "render_lost", "the renderer lost this render (restarted?)"
                ) from err
            except RendererUnavailable as err:
                unreachable += 1
                if unreachable >= 5:
                    raise JobFailed(
                        "renderer_unavailable", f"the renderer is unreachable: {err}"
                    ) from err
                continue
            unreachable = 0
            await ctx.report_progress(status.progress)
            if status.status == "succeeded":
                break
            if status.status == "failed":
                raise JobFailed(
                    "render_failed",
                    status.error_message or "the render failed",
                    {"code": status.error_code},
                )
    except asyncio.CancelledError:
        await renderer.cancel(render_id)
        raise

    output_key = f"exports/{ctx.job_id}.mp4"
    try:
        async with deps.storage.local_path(output_key) as output_path:
            info = await probe(output_path, settings.ffprobe_bin)
            size = output_path.stat().st_size
    except FileNotFoundError as err:
        raise JobFailed("render_failed", "the renderer finished but uploaded no file") from err
    return JobOutcome(
        {
            "duration_ms": info.duration_ms,
            "size_bytes": size,
            "width": info.width,
            "height": info.height,
            "fps": round(info.fps_num / info.fps_den, 3),
            "renderer": "compositor",
            "render_stats": status.stats,
        },
        output_key=output_key,
    )
