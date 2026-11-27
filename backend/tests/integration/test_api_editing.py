"""Normal editing through the API against MySQL: groups, conflicts, undo/redo, history."""

import asyncio

import pytest

from app.errors import VersionConflict
from app.services import edits
from tests.conftest import Harness
from tests.integration.helpers import create_project, edit, error_of, insert_asset, op

pytestmark = pytest.mark.integration


async def test_health(harness: Harness) -> None:
    response = await harness.client.get("/health")
    assert response.json() == {"status": "ok", "db": "ok"}


async def test_create_project_defaults(harness: Harness) -> None:
    project = await create_project(harness)
    assert project["version"] == 1
    assert project["document"]["settings"] == {"width": 1920, "height": 1080, "fps": 60}
    assert [t["kind"] for t in project["document"]["tracks"]] == ["video", "overlay"]


@pytest.mark.parametrize(
    "body, code",
    [
        ({"fps": 300}, "request_invalid"),
        ({"width": 3840, "height": 2160, "fps": 120}, "settings_too_heavy"),
    ],
)
async def test_create_project_rejects_bad_settings(
    harness: Harness, body: dict[str, int], code: str
) -> None:
    response = await harness.client.post("/projects", json={"name": "x", **body})
    assert response.status_code == 422
    assert error_of(response)["code"] == code


async def test_group_applies_atomically_and_returns_created_ids(harness: Harness) -> None:
    project = await create_project(harness)
    asset = await insert_asset(harness, project["id"], 15000)
    response = await edit(
        harness,
        project["id"],
        1,
        op("add_clip", asset_id=asset),
        op("add_text", text="Intro", timeline_start_ms=0, duration_ms=3000),
    )
    assert response.status_code == 200, response.text
    body = response.json()
    assert body["version"] == 2
    assert [len(r["created_ids"]) for r in body["results"]] == [1, 1]
    clip_id = body["results"][0]["created_ids"][0]

    response = await edit(harness, project["id"], 2, op("split_clip", clip_id=clip_id, at_ms=5000))
    clips = response.json()["document"]["tracks"][0]["clips"]
    assert [(c["timeline_start_ms"], c["source_in_ms"]) for c in clips] == [(0, 0), (5000, 5000)]


async def test_stale_version_is_rejected_and_changes_nothing(harness: Harness) -> None:
    project = await create_project(harness)
    await edit(
        harness, project["id"], 1, op("add_text", text="a", timeline_start_ms=0, duration_ms=1000)
    )
    response = await edit(
        harness, project["id"], 1, op("add_text", text="b", timeline_start_ms=0, duration_ms=1000)
    )
    assert response.status_code == 409
    assert error_of(response) == {
        "code": "version_conflict",
        "message": "project was changed; current version is 2",
        "details": {"current_version": 2},
    }
    current = (await harness.client.get(f"/projects/{project['id']}")).json()
    assert [t["text"] for t in current["document"]["tracks"][1]["items"]] == ["a"]


async def test_invalid_operation_in_group_names_its_index_and_changes_nothing(
    harness: Harness,
) -> None:
    project = await create_project(harness)
    response = await edit(
        harness,
        project["id"],
        1,
        op("add_text", text="ok", timeline_start_ms=0, duration_ms=1000),
        op("delete_clip", clip_id="missing"),
    )
    assert response.status_code == 422
    assert error_of(response)["code"] == "operation_invalid"
    assert error_of(response)["details"] == {
        "op_index": 1,
        "op": "delete_clip",
        "rule": "clip_not_found",
        "field": "clip_id",
    }
    assert (await harness.client.get(f"/projects/{project['id']}")).json()["version"] == 1


@pytest.mark.parametrize(
    "operation, details",
    [
        (
            {"op": "explode", "params": {}},
            {"op_index": 0, "op": None, "rule": "unknown_operation", "field": None},
        ),
        (
            op("split_clip", clip_id="c"),
            {"op_index": 0, "op": "split_clip", "rule": "params_invalid", "field": "at_ms"},
        ),
    ],
)
async def test_schema_errors_are_reported_as_operation_errors(
    harness: Harness, operation: dict[str, object], details: dict[str, object]
) -> None:
    project = await create_project(harness)
    response = await edit(harness, project["id"], 1, operation)
    assert response.status_code == 422
    assert error_of(response)["details"] == details


async def test_empty_group_is_rejected(harness: Harness) -> None:
    project = await create_project(harness)
    response = await edit(harness, project["id"], 1)
    assert error_of(response)["code"] == "operations_empty"


async def test_undo_redo_and_redo_branch_truncation(harness: Harness) -> None:
    project = await create_project(harness)
    pid = project["id"]

    def texts(body: dict[str, object]) -> list[str]:
        # Items starting at the same time are ordered by (random) id, so compare as a set.
        return sorted(t["text"] for t in body["document"]["tracks"][1]["items"])  # type: ignore[index]

    await edit(harness, pid, 1, op("add_text", text="a", timeline_start_ms=0, duration_ms=1000))
    await edit(harness, pid, 2, op("add_text", text="b", timeline_start_ms=0, duration_ms=1000))

    undone = (await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 3})).json()
    assert (undone["version"], texts(undone)) == (4, ["a"])
    redone = (await harness.client.post(f"/projects/{pid}/redo", json={"base_version": 4})).json()
    assert (redone["version"], texts(redone)) == (5, ["a", "b"])

    await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 5})
    await edit(harness, pid, 6, op("add_text", text="c", timeline_start_ms=0, duration_ms=1000))
    response = await harness.client.post(f"/projects/{pid}/redo", json={"base_version": 7})
    assert error_of(response)["code"] == "nothing_to_redo"

    history = (await harness.client.get(f"/projects/{pid}/history")).json()
    assert [(h["seq"], h["applied"], h["operations"][0]["params"]["text"]) for h in history] == [
        (1, True, "a"),
        (2, True, "c"),
    ]


async def test_redo_restores_identical_ids(harness: Harness) -> None:
    project = await create_project(harness)
    pid = project["id"]
    created = (
        await edit(harness, pid, 1, op("add_text", text="a", timeline_start_ms=0, duration_ms=1000))
    ).json()
    await harness.client.post(f"/projects/{pid}/undo", json={"base_version": 2})
    redone = (await harness.client.post(f"/projects/{pid}/redo", json={"base_version": 3})).json()
    assert redone["document"] == created["document"]


async def test_nothing_to_undo(harness: Harness) -> None:
    project = await create_project(harness)
    response = await harness.client.post(
        f"/projects/{project['id']}/undo", json={"base_version": 1}
    )
    assert (response.status_code, error_of(response)["code"]) == (409, "nothing_to_undo")


async def test_concurrent_saves_with_the_same_base_version_cannot_both_win(
    harness: Harness,
) -> None:
    project = await create_project(harness)

    async def save(text: str) -> str:
        async with harness.session_factory() as session:
            try:
                await edits.apply_group(
                    session,
                    project["id"],
                    1,
                    [
                        edits.OperationRequest(
                            "add_text", {"text": text, "timeline_start_ms": 0, "duration_ms": 1000}
                        )
                    ],
                )
                return "ok"
            except VersionConflict:
                return "conflict"

    outcomes = await asyncio.gather(save("a"), save("b"))
    assert sorted(outcomes) == ["conflict", "ok"]


@pytest.mark.parametrize(
    "path, code",
    [
        ("/projects/nope", "project_not_found"),
        ("/assets/nope", "asset_not_found"),
        ("/jobs/nope", "job_not_found"),
    ],
)
async def test_not_found_errors(harness: Harness, path: str, code: str) -> None:
    response = await harness.client.get(path)
    assert (response.status_code, error_of(response)["code"]) == (404, code)


async def test_delete_project_removes_rows(harness: Harness) -> None:
    project = await create_project(harness)
    await insert_asset(harness, project["id"], 1000)
    assert (await harness.client.delete(f"/projects/{project['id']}")).status_code == 204
    assert (await harness.client.get(f"/projects/{project['id']}")).status_code == 404
    assert (await harness.client.get("/projects")).json() == []
