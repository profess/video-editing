"""Agent Plan mode against MySQL (plan 09 §4.5): proposal generation, Apply's check order,
locking and idempotency, and Revise. Fake LLM, no network."""

import asyncio
import json
from collections.abc import Callable, Sequence
from typing import Any

import pytest
from sqlalchemy import select, update

from app.agent.llm import LLMResponse, Message, ScriptStep, tool_call
from app.agent.loop import PLAN_RULE
from app.agent.revise_context import STALE_NOTE
from app.db.models import JobRow, ProjectRow
from app.errors import VersionConflict
from app.jobs import handlers
from app.jobs.runner import create_job
from app.services import edits
from tests.conftest import Harness
from tests.integration.helpers import create_project, edit, error_of, insert_asset, op

pytestmark = pytest.mark.integration

Json = dict[str, Any]


# --- helpers -------------------------------------------------------------------------------


async def project_with_two_clips(h: Harness) -> tuple[str, list[str]]:
    """A project at version 2: clips of 15 s and 20 s on the main track."""
    project = await create_project(h)
    a1 = await insert_asset(h, project["id"], 15000)
    a2 = await insert_asset(h, project["id"], 20000)
    body = (
        await edit(h, project["id"], 1, op("add_clip", asset_id=a1), op("add_clip", asset_id=a2))
    ).json()
    return project["id"], [r["created_ids"][0] for r in body["results"]]


def split_then_delete_right_half(clip_id: str, at_ms: int, reply: str = "1. Cut.") -> list[Any]:
    """A script that splits, deletes the new right half (an id created in the run), and adds a
    title: the replay must reproduce the split's id exactly."""

    def delete_created(messages: Sequence[Message]) -> LLMResponse:
        created = json.loads(messages[-1]["content"])["created_ids"][0]
        return LLMResponse(
            tool_calls=[
                tool_call("delete_clip", clip_id=created, ripple=True),
                tool_call("add_text", text="Intro", timeline_start_ms=0, duration_ms=3000),
            ]
        )

    return [
        LLMResponse(tool_calls=[tool_call("split_clip", clip_id=clip_id, at_ms=at_ms)]),
        delete_created,
        LLMResponse(content=reply),
    ]


async def submit(h: Harness, pid: str, version: int, prompt: str = "edit", **extra: Any) -> Any:
    return await h.client.post(
        f"/projects/{pid}/agent", json={"base_version": version, "prompt": prompt, **extra}
    )


async def propose(
    h: Harness, pid: str, version: int, script: list[Any], prompt: str = "edit", **extra: Any
) -> Json:
    h.llm.script = script
    response = await submit(h, pid, version, prompt, mode="propose", **extra)
    assert response.status_code == 202, response.text
    job: Json = (await h.client.get(f"/jobs/{response.json()['job_id']}")).json()
    return job


async def apply(h: Harness, job_id: str) -> Any:
    return await h.client.post(f"/jobs/{job_id}/apply")


async def get_project(h: Harness, pid: str) -> Json:
    project: Json = (await h.client.get(f"/projects/{pid}")).json()
    return project


async def history(h: Harness, pid: str) -> list[Json]:
    entries: list[Json] = (await h.client.get(f"/projects/{pid}/history")).json()
    return entries


async def set_result(h: Harness, job_id: str, change: Callable[[Json], Json]) -> None:
    """Rewrite a stored job result (to simulate old, foreign, or corrupted proposals)."""
    async with h.session_factory() as session:
        job = await session.get(JobRow, job_id)
        assert job is not None and job.result is not None
        job.result = change(json.loads(json.dumps(job.result)))
        await session.commit()


def clip_ids(document: Json) -> list[str]:
    return [c["id"] for c in document["tracks"][0]["clips"]]


async def stored_job(h: Harness, job_id: str) -> JobRow:
    async with h.session_factory() as session:
        job = await session.get(JobRow, job_id)
        assert job is not None
        return job


# --- proposal generation -------------------------------------------------------------------


async def test_plan_job_proposes_without_saving(harness: Harness) -> None:
    pid, (c1, c2) = await project_with_two_clips(harness)
    before = await get_project(harness, pid)

    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))

    assert job["status"] == "succeeded", job
    result = job["result"]
    assert result["kind"] == "proposal"
    assert "version" not in result
    assert result["applied_version"] is None
    proposal = result["proposal"]
    assert (proposal["format"], proposal["base_version"]) == (1, 2)
    assert [o["op"] for o in proposal["operations"]] == ["split_clip", "delete_clip", "add_text"]
    assert proposal["document_before"] == before["document"]
    assert clip_ids(proposal["document_after"]) == [c1, c2]
    # Nothing saved: same version, document, and history.
    assert await get_project(harness, pid) == before
    assert len(await history(harness, pid)) == 1
    # The plan rule reached the model, and the job input records the mode.
    assert PLAN_RULE in harness.llm.requests[0][0]["content"]
    assert (await stored_job(harness, job["id"])).input["mode"] == "propose"


async def test_plan_job_without_edits_has_a_null_proposal(harness: Harness) -> None:
    pid, _ = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, [LLMResponse(content="Crossfades are not supported.")])
    assert job["status"] == "succeeded"
    assert (job["result"]["kind"], job["result"]["proposal"]) == ("proposal", None)
    assert (await apply(harness, job["id"])).status_code == 404


async def test_oversized_proposal_fails_and_saves_nothing(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setattr(handlers, "MAX_PROPOSAL_BYTES", 500)
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    assert (job["status"], job["error"]["code"]) == ("failed", "proposal_too_large")
    assert (await get_project(harness, pid))["version"] == 2


async def test_manual_edit_during_a_plan_run_keeps_the_proposal(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)

    def edit_then_split(messages: Sequence[Message]) -> LLMResponse:
        return LLMResponse(tool_calls=[tool_call("split_clip", clip_id=c1, at_ms=5000)])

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
                return edit_then_split(messages)
            return LLMResponse(content="1. Split.")

    harness.app.state.deps.llm = EditsWhileThinking()
    response = await submit(harness, pid, 2, mode="propose")
    job = (await harness.client.get(f"/jobs/{response.json()['job_id']}")).json()
    assert job["status"] == "succeeded", job
    assert job["result"]["proposal"]["base_version"] == 2
    assert (await get_project(harness, pid))["version"] == 3  # only the manual edit
    # The proposal is now stale.
    stale = await apply(harness, job["id"])
    assert (stale.status_code, error_of(stale)["code"]) == (409, "version_conflict")
    assert error_of(stale)["details"] == {"current_version": 3}


@pytest.mark.parametrize(
    "mode, status, base_version",
    [("propose", "succeeded", 3), ("apply", "failed", None)],
    ids=["plan-uses-latest", "normal-conflicts"],
)
async def test_edit_between_submit_and_job_start(
    harness: Harness, mode: str, status: str, base_version: int | None
) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    async with harness.session_factory() as session:
        job_row = await create_job(
            session, pid, "agent", {"base_version": 2, "prompt": "split", "mode": mode}
        )
    await edit(harness, pid, 2, op("add_text", text="user", timeline_start_ms=0, duration_ms=500))
    harness.llm.script = [
        LLMResponse(tool_calls=[tool_call("split_clip", clip_id=c1, at_ms=5000)]),
        LLMResponse(content="Split."),
    ]
    await harness.app.state.deps.runner.run(job_row.id)

    job = (await harness.client.get(f"/jobs/{job_row.id}")).json()
    assert job["status"] == status, job
    if base_version is None:
        assert job["error"]["code"] == "version_conflict"
    else:
        assert job["result"]["proposal"]["base_version"] == base_version
        assert (await apply(harness, job_row.id)).json() == {"applied_version": 4}


async def test_job_input_without_mode_runs_as_normal(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    async with harness.session_factory() as session:
        job_row = await create_job(session, pid, "agent", {"base_version": 2, "prompt": "split"})
    harness.llm.script = [
        LLMResponse(tool_calls=[tool_call("split_clip", clip_id=c1, at_ms=5000)]),
        LLMResponse(content="Split."),
    ]
    await harness.app.state.deps.runner.run(job_row.id)
    job = (await harness.client.get(f"/jobs/{job_row.id}")).json()
    assert (job["result"]["kind"], job["result"]["version"]) == ("applied", 3)
    assert PLAN_RULE not in harness.llm.requests[0][0]["content"]


async def test_legacy_agent_result_without_kind_is_served_as_is(harness: Harness) -> None:
    project = await create_project(harness)
    legacy = {"reply": "Done.", "operations": [], "version": 1, "llm_calls": 1, "looked_at": []}
    async with harness.session_factory() as session:
        session.add(
            JobRow(
                id="old",
                project_id=project["id"],
                kind="agent",
                status="succeeded",
                input={"base_version": 1, "prompt": "x"},
                result=legacy,
            )
        )
        await session.commit()
    assert (await harness.client.get("/jobs/old")).json()["result"] == legacy
    assert (await apply(harness, "old")).status_code == 404


# --- Apply ---------------------------------------------------------------------------------


async def test_apply_saves_exactly_the_reviewed_document_as_one_group(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    proposal = job["result"]["proposal"]

    response = await apply(harness, job["id"])

    assert response.json() == {"applied_version": 3}
    saved = await get_project(harness, pid)
    assert (saved["version"], saved["document"]) == (3, proposal["document_after"])
    entries = await history(harness, pid)
    assert [(e["seq"], e["actor"], e["agent_job_id"]) for e in entries] == [
        (1, "user", None),
        (2, "agent", job["id"]),
    ]
    assert [o["created_ids"] for o in entries[1]["operations"]] == [
        o["created_ids"] for o in proposal["operations"]
    ]
    assert (await harness.client.get(f"/jobs/{job['id']}")).json()["result"]["applied_version"] == 3
    # Ordinary undo and redo.
    undone = await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 3})
    assert undone.json()["document"] == proposal["document_before"]
    redone = await harness.client.post(f"/projects/{pid}/redo", json={"base_version": 4})
    assert redone.json()["document"] == proposal["document_after"]


def _no_proposal(result: Json) -> Json:
    return {**result, "proposal": None}


def _kind_applied(result: Json) -> Json:
    return {**result, "kind": "applied", "version": 2}


def _format(value: Any) -> Callable[[Json], Json]:
    return lambda r: {**r, "proposal": {**r["proposal"], "format": value}}


def _base(value: Any) -> Callable[[Json], Json]:
    return lambda r: {**r, "proposal": {**r["proposal"], "base_version": value}}


def _after(change: Callable[[Json], None]) -> Callable[[Json], Json]:
    def rewrite(result: Json) -> Json:
        change(result["proposal"]["document_after"])
        return result

    return rewrite


def _ids(index: int, ids: list[str]) -> Callable[[Json], Json]:
    def rewrite(result: Json) -> Json:
        result["proposal"]["operations"][index]["created_ids"] = ids
        return result

    return rewrite


def _op_params(index: int, **params: Any) -> Callable[[Json], Json]:
    def rewrite(result: Json) -> Json:
        result["proposal"]["operations"][index]["params"].update(params)
        return result

    return rewrite


def _drop_tracks(result: Json) -> Json:
    del result["proposal"]["document_after"]["tracks"]
    return result


def _rename_text(document: Json) -> None:
    document["tracks"][1]["items"][0]["text"] = "Not what was reviewed"


@pytest.mark.parametrize(
    "tamper, status, code",
    [
        (_no_proposal, 404, "job_not_found"),
        (_kind_applied, 404, "job_not_found"),
        (_format(2), 409, "proposal_unsupported"),
        (_format(None), 409, "proposal_unsupported"),
        (_base("2"), 409, "proposal_replay_failed"),
        (_base(1), 409, "version_conflict"),
        (_after(_rename_text), 409, "proposal_replay_failed"),
        (_ids(0, []), 409, "proposal_replay_failed"),
        (_ids(0, ["x", "y"]), 409, "proposal_replay_failed"),
        (_ids(2, ["other-text-id"]), 409, "proposal_replay_failed"),
        (_op_params(0, at_ms=999999), 409, "proposal_replay_failed"),
        (_drop_tracks, 409, "proposal_replay_failed"),
    ],
    ids=[
        "1-null-proposal",
        "1-applied-kind",
        "3-unknown-format",
        "3-missing-format",
        "4-non-integer-base",
        "4-stale-base",
        "5-document-differs",
        "5-id-missing",
        "5-id-left-unused",
        "5-different-id",
        "5-operation-invalid",
        "5-invalid-document",
    ],
)
async def test_apply_check_order(
    harness: Harness, tamper: Callable[[Json], Json], status: int, code: str
) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    await set_result(harness, job["id"], tamper)
    before = await get_project(harness, pid)

    response = await apply(harness, job["id"])

    assert (response.status_code, error_of(response)["code"]) == (status, code)
    assert await get_project(harness, pid) == before
    assert len(await history(harness, pid)) == 1
    stored = await stored_job(harness, job["id"])
    assert (stored.result or {}).get("applied_version") is None


@pytest.mark.parametrize("status", ["queued", "running", "failed"])
async def test_apply_of_an_unfinished_or_failed_job_is_not_found(
    harness: Harness, status: str
) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    async with harness.session_factory() as session:
        await session.execute(update(JobRow).where(JobRow.id == job["id"]).values(status=status))
        await session.commit()
    response = await apply(harness, job["id"])
    assert (response.status_code, error_of(response)["code"]) == (404, "job_not_found")


async def test_apply_of_a_missing_or_export_job_is_not_found(harness: Harness) -> None:
    pid, _ = await project_with_two_clips(harness)
    async with harness.session_factory() as session:
        session.add(JobRow(id="exp", project_id=pid, kind="export", status="succeeded", input={}))
        await session.commit()
    for job_id in ("missing", "exp"):
        response = await apply(harness, job_id)
        assert (response.status_code, error_of(response)["code"]) == (404, "job_not_found")


@pytest.mark.parametrize("later", ["nothing", "edit", "undo"])
async def test_apply_retry_returns_the_original_version(harness: Harness, later: str) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    assert (await apply(harness, job["id"])).json() == {"applied_version": 3}
    if later == "edit":
        await edit(
            harness, pid, 3, op("add_text", text="later", timeline_start_ms=0, duration_ms=500)
        )
    elif later == "undo":
        await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 3})
    version = (await get_project(harness, pid))["version"]

    retry = await apply(harness, job["id"])

    assert (retry.status_code, retry.json()) == (200, {"applied_version": 3})
    assert (await get_project(harness, pid))["version"] == version
    assert [e["agent_job_id"] for e in await history(harness, pid)].count(job["id"]) == 1


async def test_concurrent_applies_write_one_group(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))

    responses = await asyncio.gather(*(apply(harness, job["id"]) for _ in range(3)))

    assert [(r.status_code, r.json()) for r in responses] == [(200, {"applied_version": 3})] * 3
    assert (await get_project(harness, pid))["version"] == 3
    assert [e["agent_job_id"] for e in await history(harness, pid)].count(job["id"]) == 1


@pytest.mark.parametrize("first", ["apply", "manual"])
async def test_apply_and_manual_edit_race(harness: Harness, first: str) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    manual = op("add_text", text="manual", timeline_start_ms=0, duration_ms=500)

    if first == "apply":
        assert (await apply(harness, job["id"])).status_code == 200
        response = await edit(harness, pid, 2, manual)
        assert (response.status_code, error_of(response)["code"]) == (409, "version_conflict")
        assert (await stored_job(harness, job["id"])).result["applied_version"] == 3  # type: ignore[index]
    else:
        assert (await edit(harness, pid, 2, manual)).status_code == 200
        response = await apply(harness, job["id"])
        assert (response.status_code, error_of(response)["code"]) == (409, "version_conflict")
        assert [e["actor"] for e in await history(harness, pid)] == ["user", "user"]
        assert (await stored_job(harness, job["id"])).result["applied_version"] is None  # type: ignore[index]


async def test_apply_and_manual_edit_at_the_same_time_one_wins(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    applied, manual = await asyncio.gather(
        apply(harness, job["id"]),
        edit(harness, pid, 2, op("add_text", text="manual", timeline_start_ms=0, duration_ms=500)),
    )
    assert sorted([applied.status_code, manual.status_code]) == [200, 409]
    assert (await get_project(harness, pid))["version"] == 3
    assert len(await history(harness, pid)) == 2


async def test_caller_owned_save_raises_on_conflict_without_rolling_back(
    harness: Harness,
) -> None:
    pid, _ = await project_with_two_clips(harness)
    async with harness.session_factory() as session:
        row = (await session.execute(select(ProjectRow).where(ProjectRow.id == pid))).scalar_one()
        document = edits.document_of(row)
        with pytest.raises(VersionConflict) as conflict:
            await edits._save(session, row, 1, document, 0, rollback_on_conflict=False)
        assert conflict.value.current_version == 2  # the row's own version
        assert session.in_transaction()  # the caller still owns the transaction
        assert row.name == "test"  # not expired by a rollback
        await session.rollback()


# --- Revise --------------------------------------------------------------------------------


async def test_revise_sends_feedback_and_bounded_context_on_the_latest_project(
    harness: Harness,
) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    first = await propose(
        harness, pid, 2, split_then_delete_right_half(c1, 10000, "1. Cut 0:10-0:15."), "Cut it"
    )
    await edit(harness, pid, 2, op("add_text", text="manual", timeline_start_ms=0, duration_ms=500))
    harness.llm.requests.clear()

    revised = await propose(
        harness,
        pid,
        3,
        split_then_delete_right_half(c1, 12000),
        "keep the first second",
        revise={"previous_job_id": first["id"]},
    )

    assert revised["status"] == "succeeded", revised
    assert revised["result"]["proposal"]["base_version"] == 3
    sent = harness.llm.requests[0][1]["content"]
    assert "Original request:\nCut it" in sent
    assert "1. Cut 0:10-0:15." in sent
    assert '- split_clip {"at_ms":10000,' in sent
    assert STALE_NOTE in sent  # the previous proposal was made on version 2
    assert sent.endswith("1. keep the first second")
    stored = (await stored_job(harness, revised["id"])).input
    assert stored["root_prompt"] == "Cut it"
    assert stored["feedback_history"] == ["keep the first second"]
    assert stored["previous_job_id"] == first["id"]
    assert stored["prompt"] == "keep the first second"


async def test_revise_chain_keeps_the_last_five_feedbacks_and_rerun_keeps_them(
    harness: Harness,
) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000), "root")
    for n in range(6):
        job = await propose(
            harness,
            pid,
            2,
            split_then_delete_right_half(c1, 10000),
            f"feedback {n}",
            revise={"previous_job_id": job["id"]},
        )
    stored = (await stored_job(harness, job["id"])).input
    assert stored["root_prompt"] == "root"
    assert stored["feedback_history"] == [f"feedback {n}" for n in range(1, 6)]
    previous = stored["previous_job_id"]

    # Re-run of the last revision: same prompt and revise input → the same history.
    rerun = await propose(
        harness,
        pid,
        2,
        split_then_delete_right_half(c1, 10000),
        "feedback 5",
        revise={"previous_job_id": previous},
    )
    assert (await stored_job(harness, rerun["id"])).input["feedback_history"] == stored[
        "feedback_history"
    ]


async def _null_proposal_job(h: Harness, pid: str, clip: str) -> str:
    return str((await propose(h, pid, 2, [LLMResponse(content="Nothing to do.")]))["id"])


async def _applied_proposal_job(h: Harness, pid: str, clip: str) -> str:
    job = await propose(h, pid, 2, split_then_delete_right_half(clip, 10000))
    await apply(h, job["id"])
    return str(job["id"])


async def _normal_job(h: Harness, pid: str, clip: str) -> str:
    h.llm.script = [LLMResponse(content="Nothing.")]
    return str((await submit(h, pid, 2)).json()["job_id"])


async def _failed_plan_job(h: Harness, pid: str, clip: str) -> str:
    h.llm.script = []
    return str((await submit(h, pid, 2, mode="propose")).json()["job_id"])


async def _unsupported_format_job(h: Harness, pid: str, clip: str) -> str:
    job = await propose(h, pid, 2, split_then_delete_right_half(clip, 10000))
    await set_result(h, job["id"], _format(2))
    return str(job["id"])


async def _other_project_job(h: Harness, pid: str, clip: str) -> str:
    other, (c1, _) = await project_with_two_clips(h)
    return str((await propose(h, other, 2, split_then_delete_right_half(c1, 10000)))["id"])


async def _missing_job(h: Harness, pid: str, clip: str) -> str:
    return "missing"


@pytest.mark.parametrize(
    "previous",
    [
        _null_proposal_job,
        _applied_proposal_job,
        _normal_job,
        _failed_plan_job,
        _unsupported_format_job,
        _other_project_job,
        _missing_job,
    ],
    ids=[
        "null-proposal",
        "applied",
        "normal-job",
        "failed",
        "unsupported-format",
        "other-project",
        "missing",
    ],
)
async def test_revise_of_an_ineligible_job_is_rejected_on_submit(
    harness: Harness, previous: Callable[[Harness, str, str], Any]
) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    previous_id = await previous(harness, pid, c1)
    version = (await get_project(harness, pid))["version"]

    response = await submit(
        harness, pid, version, "feedback", mode="propose", revise={"previous_job_id": previous_id}
    )

    assert (response.status_code, error_of(response)["code"]) == (422, "revise_not_allowed")


async def test_revise_requires_plan_mode_and_checks_the_version_first(harness: Harness) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    job = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    normal = await submit(harness, pid, 2, "x", revise={"previous_job_id": job["id"]})
    assert (normal.status_code, error_of(normal)["code"]) == (422, "revise_not_allowed")
    stale = await submit(harness, pid, 1, "x", mode="apply", revise={"previous_job_id": "nope"})
    assert (stale.status_code, error_of(stale)["code"]) == (409, "version_conflict")


@pytest.mark.parametrize(
    "outcome",
    [[], [LLMResponse(content="I changed nothing.")]],
    ids=["failed-revision", "no-edit-revision"],
)
async def test_unsuccessful_revision_leaves_the_previous_proposal_applicable(
    harness: Harness, outcome: list[ScriptStep]
) -> None:
    pid, (c1, _) = await project_with_two_clips(harness)
    first = await propose(harness, pid, 2, split_then_delete_right_half(c1, 10000))
    revision = await propose(
        harness, pid, 2, outcome, "feedback", revise={"previous_job_id": first["id"]}
    )
    assert revision["status"] == "failed" or revision["result"]["proposal"] is None
    assert (await apply(harness, first["id"])).json() == {"applied_version": 3}
