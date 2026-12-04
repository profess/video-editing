"""Footage index API and recovery, and the agent job reading the index (plan 03 §4.4-4.7).
Rows are written directly: no media files, no FFmpeg."""

from typing import Any

from app.agent.llm import LLMResponse, tool_call
from app.db.models import AnalysisRow, JobRow
from app.domain.footage import Sentence, SilencesData, TranscriptData, Word
from app.domain.types import Ms
from app.services.analysis import fail_interrupted_analyses
from tests.conftest import Harness
from tests.integration.helpers import create_project, edit, error_of, insert_asset, op
from tests.support.dsl import s


async def set_rows(h: Harness, asset_id: str, **layers: tuple[str, dict[str, Any] | None]) -> None:
    async with h.session_factory() as session:
        for layer, (status, data) in layers.items():
            session.add(
                AnalysisRow(
                    asset_id=asset_id, layer=layer, status=status, analyzer_version=1, data=data
                )
            )
        await session.commit()


async def test_assets_without_rows_report_every_layer_pending(harness: Harness) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))
    [asset] = (await harness.client.get(f"/projects/{project['id']}/assets")).json()
    assert asset["analysis"] == dict.fromkeys(
        ["silences", "transcript", "shots", "captions"], "pending"
    )
    layers = (await harness.client.get(f"/assets/{asset_id}/index")).json()["layers"]
    assert layers["shots"] == {"status": "pending", "error": None, "data": None}


async def test_reanalysis_is_refused_while_a_job_is_queued(harness: Harness) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))
    async with harness.session_factory() as session:
        session.add(
            JobRow(
                id="j1",
                project_id=project["id"],
                kind="analyze",
                status="queued",
                input={"asset_id": asset_id, "layers": ["shots"]},
            )
        )
        await session.commit()
    response = await harness.client.post(f"/assets/{asset_id}/analyze", json={"force": True})
    assert (response.status_code, error_of(response)["code"]) == (409, "analysis_running")


async def test_a_missing_file_fails_every_requested_layer(harness: Harness) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))  # row only, no file
    response = await harness.client.post(
        f"/assets/{asset_id}/analyze", json={"layers": ["silences", "shots"]}
    )
    job = (await harness.client.get(f"/jobs/{response.json()['job_id']}")).json()
    assert (job["status"], job["error"]["code"]) == ("failed", "asset_missing")
    analysis = (await harness.client.get(f"/assets/{asset_id}")).json()["analysis"]
    assert analysis == {
        "silences": "failed",
        "transcript": "pending",
        "shots": "failed",
        "captions": "pending",
    }


async def test_restart_fails_layers_left_pending_or_running(harness: Harness) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))
    await set_rows(
        harness,
        asset_id,
        silences=("ready", {"items": []}),
        transcript=("running", None),
        shots=("pending", None),
    )
    assert await fail_interrupted_analyses(harness.session_factory) == 2
    layers = (await harness.client.get(f"/assets/{asset_id}/index")).json()["layers"]
    assert [layers[x]["status"] for x in ("silences", "transcript", "shots")] == [
        "ready",
        "failed",
        "failed",
    ]
    assert layers["transcript"]["error"] == "interrupted by a server restart"


async def test_the_agent_job_reads_the_index_and_cuts_with_remove_ranges(
    harness: Harness,
) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))
    added = await edit(
        harness, project["id"], 1, op("add_clip", asset_id=asset_id, timeline_start_ms=0)
    )
    assert added.status_code == 200, added.text
    transcript = TranscriptData(
        language="en",
        sentences=[
            Sentence(
                start_ms=Ms(2000),
                end_ms=Ms(3000),
                text="um okay",
                words=[
                    Word(start_ms=Ms(2000), end_ms=Ms(2400), text=" um"),
                    Word(start_ms=Ms(2400), end_ms=Ms(3000), text=" okay"),
                ],
            )
        ],
    )
    silences = SilencesData.model_validate({"items": [{"start_ms": 5000, "end_ms": 6000}]})
    await set_rows(
        harness,
        asset_id,
        silences=("ready", silences.model_dump()),
        transcript=("ready", transcript.model_dump()),
    )
    harness.llm.script = [
        LLMResponse(tool_calls=[tool_call("find_in_transcript", query="um")]),
        LLMResponse(
            tool_calls=[
                tool_call(
                    "remove_ranges",
                    ranges=[
                        {"start_ms": 2000, "end_ms": 2400},
                        {"start_ms": 5000, "end_ms": 6000},
                    ],
                )
            ]
        ),
        LLMResponse(content="Removed the um and the silence."),
    ]
    response = await harness.client.post(
        f"/projects/{project['id']}/agent", json={"base_version": 2, "prompt": "tighten it"}
    )
    job = (await harness.client.get(f"/jobs/{response.json()['job_id']}")).json()
    assert job["status"] == "succeeded", job
    assert job["result"]["looked_at"] == [{"tool": "find_in_transcript", "args": {"query": "um"}}]

    system = harness.llm.requests[0][0]["content"]
    assert "SILENCE" in system and 'SAID: "um okay"' in system
    found = harness.llm.requests[1][-1]["content"]
    assert '"start_ms": 2000, "end_ms": 2400' in found

    doc = (await harness.client.get(f"/projects/{project['id']}")).json()["document"]
    clips = doc["tracks"][0]["clips"]
    assert [(c["timeline_start_ms"], c["source_in_ms"], c["source_out_ms"]) for c in clips] == [
        (0, 0, 2000),
        (2000, 2400, 5000),
        (4600, 6000, 10000),
    ]


async def test_by_default_the_agent_is_never_offered_frames(harness: Harness) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))
    added = await edit(
        harness, project["id"], 1, op("add_clip", asset_id=asset_id, timeline_start_ms=0)
    )
    assert added.status_code == 200, added.text
    harness.llm.script = [LLMResponse(content="Nothing to do.")]
    response = await harness.client.post(
        f"/projects/{project['id']}/agent", json={"base_version": 2, "prompt": "look at it"}
    )
    job = (await harness.client.get(f"/jobs/{response.json()['job_id']}")).json()
    assert job["status"] == "succeeded", job
    offered = {t["function"]["name"] for t in harness.llm.tools_requests[0]}
    assert "view_frames" not in offered and {"get_silences", "find_fillers"} <= offered
    assert "view_frames" not in harness.llm.requests[0][0]["content"]


async def test_the_agent_job_removes_fillers_with_find_fillers(harness: Harness) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))
    added = await edit(
        harness, project["id"], 1, op("add_clip", asset_id=asset_id, timeline_start_ms=0)
    )
    assert added.status_code == 200, added.text
    transcript = TranscriptData(
        language="en",
        sentences=[
            Sentence(
                start_ms=Ms(2000),
                end_ms=Ms(3000),
                text="um okay",
                words=[
                    Word(start_ms=Ms(2000), end_ms=Ms(2400), text=" um"),
                    Word(start_ms=Ms(2400), end_ms=Ms(3000), text=" okay"),
                ],
            )
        ],
    )
    await set_rows(harness, asset_id, transcript=("ready", transcript.model_dump()))
    harness.llm.script = [
        LLMResponse(tool_calls=[tool_call("find_fillers")]),
        LLMResponse(
            tool_calls=[tool_call("remove_ranges", ranges=[{"start_ms": 2000, "end_ms": 2400}])]
        ),
        LLMResponse(content="Removed the um."),
    ]
    response = await harness.client.post(
        f"/projects/{project['id']}/agent", json={"base_version": 2, "prompt": "remove the ums"}
    )
    job = (await harness.client.get(f"/jobs/{response.json()['job_id']}")).json()
    assert job["status"] == "succeeded", job
    found = harness.llm.requests[1][-1]["content"]
    assert '"start_ms": 2000, "end_ms": 2400' in found

    doc = (await harness.client.get(f"/projects/{project['id']}")).json()["document"]
    clips = doc["tracks"][0]["clips"]
    assert [(c["timeline_start_ms"], c["source_in_ms"], c["source_out_ms"]) for c in clips] == [
        (0, 0, 2000),
        (2000, 2400, 10000),
    ]


async def test_deleting_a_project_deletes_its_index(harness: Harness) -> None:
    project = await create_project(harness)
    asset_id = await insert_asset(harness, project["id"], s(10))
    await set_rows(harness, asset_id, shots=("ready", {"items": []}))
    assert (await harness.client.delete(f"/projects/{project['id']}")).status_code == 204
    async with harness.session_factory() as session:
        assert await session.get(AnalysisRow, (asset_id, "shots")) is None
