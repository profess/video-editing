"""Job handlers: the agent job (plan §6.1) and the export job (plan §8.2)."""

import tempfile
from collections.abc import Callable
from contextlib import AsyncExitStack
from pathlib import Path
from typing import TYPE_CHECKING

from app.agent.loop import AgentFailed, run_agent
from app.domain.document import ProjectDocument
from app.domain.types import new_uuid
from app.errors import OperationInvalid, VersionConflict
from app.jobs.runner import Handler, JobContext, JobFailed, JobOutcome
from app.media.probe import probe
from app.operations import EditContext
from app.render.compiler import RenderError, compile_export
from app.render.runner import FfmpegFailed, run_ffmpeg
from app.services.edits import OperationRequest, apply_group
from app.services.projects import document_of, get_project, list_assets, load_asset_infos

if TYPE_CHECKING:
    from app.deps import AppDeps


def make_handlers(deps_ref: Callable[[], "AppDeps"]) -> dict[str, Handler]:
    """Handlers look up dependencies lazily, so the runner can be built before AppDeps."""

    async def agent(ctx: JobContext) -> JobOutcome:
        return await run_agent_job(deps_ref(), ctx)

    async def export(ctx: JobContext) -> JobOutcome:
        return await run_export_job(deps_ref(), ctx)

    return {"agent": agent, "export": export}


async def run_agent_job(deps: "AppDeps", ctx: JobContext) -> JobOutcome:
    base_version = int(ctx.input["base_version"])
    async with deps.session_factory() as session:
        row = await get_project(session, ctx.project_id)
        if row.version != base_version:
            raise JobFailed(
                "version_conflict",
                f"project changed before the agent started; current version is {row.version}",
                {"current_version": row.version},
            )
        doc = document_of(row)
        assets = await load_asset_infos(session, ctx.project_id)

    try:
        result = await run_agent(
            ctx.input["prompt"],
            doc,
            EditContext(assets=assets, new_id=new_uuid),
            deps.llm,
            max_llm_calls=deps.settings.agent_max_llm_calls,
            timeout_s=deps.settings.agent_timeout_s,
        )
    except AgentFailed as err:
        raise JobFailed(err.code, err.message, err.details) from err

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

    return JobOutcome(
        {
            "reply": result.reply,
            "operations": [a.to_dict() for a in result.applied],
            "version": version,
            "llm_calls": result.llm_calls,
        }
    )


async def run_export_job(deps: "AppDeps", ctx: JobContext) -> JobOutcome:
    doc = ProjectDocument.model_validate(ctx.input["document"])
    async with deps.session_factory() as session:
        assets = await load_asset_infos(session, ctx.project_id)
        keys = {row.id: row.original_key for row in await list_assets(session, ctx.project_id)}

    output_key = f"exports/{ctx.job_id}.mp4"
    async with AsyncExitStack() as stack:
        inputs: dict[str, str] = {}
        for clip in doc.video_track.clips:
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
