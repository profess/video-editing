"""Agent and export jobs through the API, with a fake LLM (no network)."""

from collections.abc import Sequence

import pytest

from app.agent.llm import LLMResponse, Message, tool_call
from app.db.models import JobRow
from app.jobs.runner import fail_interrupted_jobs
from app.services import edits
from tests.conftest import Harness
from tests.integration.helpers import create_project, edit, error_of, insert_asset, op

pytestmark = pytest.mark.integration


async def project_with_two_clips(h: Harness) -> tuple[str, list[str]]:
    project = await create_project(h)
    a1 = await insert_asset(h, project["id"], 15000)
    a2 = await insert_asset(h, project["id"], 20000)
    body = (
        await edit(h, project["id"], 1, op("add_clip", asset_id=a1), op("add_clip", asset_id=a2))
    ).json()
    return project["id"], [r["created_ids"][0] for r in body["results"]]


async def run_agent(h: Harness, pid: str, version: int, prompt: str = "edit") -> dict[str, object]:
    response = await h.client.post(
        f"/projects/{pid}/agent", json={"base_version": version, "prompt": prompt}
    )
    assert response.status_code == 202, response.text
    job: dict[str, object] = (await h.client.get(f"/jobs/{response.json()['job_id']}")).json()
    return job


async def test_agent_job_applies_one_undoable_group(harness: Harness) -> None:
    pid, (c1, c2) = await project_with_two_clips(harness)
    harness.llm.script = [
        LLMResponse(tool_calls=[tool_call("split_clip", clip_id=c1, at_ms=10000)]),
        lambda messages: LLMResponse(
            tool_calls=[
                tool_call("delete_clip", clip_id=_created(messages), ripple=True),
                tool_call("add_text", text="Intro", timeline_start_ms=0, duration_ms=3000),
            ]
        ),
        LLMResponse(content="Cut 0:10-0:15 and added a title."),
    ]
    job = await run_agent(harness, pid, 2)
    assert job["status"] == "succeeded", job
    result = job["result"]
    assert result["reply"] == "Cut 0:10-0:15 and added a title."  # type: ignore[index]
    assert result["version"] == 3  # type: ignore[index]
    assert [o["op"] for o in result["operations"]] == ["split_clip", "delete_clip", "add_text"]  # type: ignore[index]

    project = (await harness.client.get(f"/projects/{pid}")).json()
    clips = project["document"]["tracks"][0]["clips"]
    assert [(c["id"], c["timeline_start_ms"]) for c in clips] == [(c1, 0), (c2, 10000)]

    history = (await harness.client.get(f"/projects/{pid}/history")).json()
    assert [(h["actor"], h["agent_job_id"]) for h in history][-1] == ("agent", job["id"])

    undone = (await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 3})).json()
    assert len(undone["document"]["tracks"][0]["clips"]) == 2
    assert undone["document"]["tracks"][1]["items"] == []


def _created(messages: Sequence[Message]) -> str:
    import json

    result = json.loads(messages[-1]["content"])
    created: str = result["created_ids"][0]
    return created


async def test_agent_that_changes_nothing_succeeds_without_a_new_version(harness: Harness) -> None:
    pid, _ = await project_with_two_clips(harness)
    harness.llm.script = [LLMResponse(content="Crossfades are not supported yet.")]
    job = await run_agent(harness, pid, 2, "add a crossfade")
    assert job["status"] == "succeeded"
    assert job["result"]["version"] == 2  # type: ignore[index]
    assert (await harness.client.get(f"/projects/{pid}")).json()["version"] == 2


async def test_agent_failure_saves_nothing(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    limit = harness.app.state.deps.settings.agent_max_llm_calls
    harness.llm.script = [LLMResponse(tool_calls=[tool_call("delete_clip", clip_id=c1)])] * limit
    job = await run_agent(harness, pid, 2)
    assert job["status"] == "failed"
    assert job["error"]["code"] == "step_limit"  # type: ignore[index]
    assert (await harness.client.get(f"/projects/{pid}")).json()["version"] == 2


async def test_agent_conflict_when_project_changes_during_the_run(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)

    class EditsWhileThinking:
        calls = 0

        async def complete(self, messages: Sequence[Message], tools: object) -> LLMResponse:
            self.calls += 1
            if self.calls == 1:
                async with harness.session_factory() as session:
                    await edits.apply_group(
                        session,
                        pid,
                        2,
                        [
                            edits.OperationRequest(
                                "add_text",
                                {"text": "user", "timeline_start_ms": 0, "duration_ms": 500},
                            )
                        ],
                    )
                return LLMResponse(tool_calls=[tool_call("delete_clip", clip_id=c1)])
            return LLMResponse(content="done")

    harness.app.state.deps.llm = EditsWhileThinking()
    job = await run_agent(harness, pid, 2)
    assert job["status"] == "failed"
    assert job["error"]["code"] == "version_conflict"  # type: ignore[index]
    project = (await harness.client.get(f"/projects/{pid}")).json()
    assert len(project["document"]["tracks"][0]["clips"]) == 2


async def test_agent_rejects_stale_version_immediately(harness: Harness) -> None:
    pid, _ = await project_with_two_clips(harness)
    response = await harness.client.post(
        f"/projects/{pid}/agent", json={"base_version": 1, "prompt": "x"}
    )
    assert (response.status_code, error_of(response)["code"]) == (409, "version_conflict")


async def test_export_of_empty_project_is_rejected(harness: Harness) -> None:
    project = await create_project(harness)
    response = await harness.client.post(
        f"/projects/{project['id']}/exports", json={"base_version": 1}
    )
    assert (response.status_code, error_of(response)["code"]) == (422, "project_empty")


async def test_export_with_unprepared_files_does_not_queue(harness: Harness) -> None:
    pid, _ = await project_with_two_clips(harness)
    response = await harness.client.post(f"/projects/{pid}/exports", json={"base_version": 2})
    assert (response.status_code, error_of(response)["code"]) == (409, "media_not_ready")
    assert (await harness.client.get(f"/projects/{pid}/jobs")).json() == []


async def test_jobs_left_running_are_marked_interrupted_on_startup(harness: Harness) -> None:
    project = await create_project(harness)
    async with harness.session_factory() as session:
        session.add(
            JobRow(id="j1", project_id=project["id"], kind="export", status="running", input={})
        )
        await session.commit()
    assert await fail_interrupted_jobs(harness.session_factory) == 1
    job = (await harness.client.get("/jobs/j1")).json()
    assert (job["status"], job["error"]["code"]) == ("failed", "interrupted")
    jobs = (await harness.client.get(f"/projects/{project['id']}/jobs")).json()
    assert [j["id"] for j in jobs] == ["j1"]


async def test_agent_adds_muted_b_roll_and_music_as_one_group(harness: Harness) -> None:
    pid, _ = await project_with_two_clips(harness)
    b_roll = await insert_asset(harness, pid, 10000)
    music = await insert_asset(harness, pid, 60000, has_video=False)
    harness.llm.script = [
        LLMResponse(
            tool_calls=[
                tool_call(
                    "add_clip",
                    asset_id=b_roll,
                    timeline_start_ms=5000,
                    source_out_ms=5000,
                    new_track={"kind": "video"},
                )
            ]
        ),
        lambda messages: LLMResponse(
            tool_calls=[
                tool_call(
                    "update_track",
                    track_id=_created(messages),
                    muted=True,
                )
            ]
        ),
        LLMResponse(tool_calls=[tool_call("add_track", kind="audio", sync_lock=False)]),
        lambda messages: LLMResponse(
            tool_calls=[
                tool_call(
                    "add_clip",
                    asset_id=music,
                    track_id=_created(messages),
                    timeline_start_ms=0,
                )
            ]
        ),
        LLMResponse(content="Added B-roll and a music bed."),
    ]
    job = await run_agent(harness, pid, 2)
    assert job["status"] == "succeeded", job
    tracks = (await harness.client.get(f"/projects/{pid}")).json()["document"]["tracks"]
    upper = [track for track in tracks if track["kind"] == "video"][1]
    audio = next(track for track in tracks if track["kind"] == "audio")
    assert upper["muted"] and upper["clips"][0]["asset_id"] == b_roll
    assert not audio["sync_lock"] and audio["clips"][0]["source_out_ms"] == 60000
    undone = await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 3})
    assert [track["kind"] for track in undone.json()["document"]["tracks"]] == ["video", "overlay"]
