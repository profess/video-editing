"""Shared operation case files: the cross-implementation oracle (DECISIONS 064).

The cases live in `cases/operations/*.json` at the repo root, outside the backend, because a
second implementation of the operations (the desktop app) runs the same files. Each
file is `{"description": ..., "cases": [...]}`; each case is:

    {
      "id": "S1 sync-locked track after the edit moves left",
      "document": {...},            # compact ProjectDocument: defaults omitted, `kind` kept
      "assets": {"a1": {...}},      # AssetInfo fields by asset id (EditContext.assets)
      "operations": [{"name": "delete_clip", "params": {...}}],   # applied in order
      "expect": {                   # either expect ...
        "tracks": {"video": "[c1 0s-10s a1@0s] ..."},   # notation per track; others unchecked
        "layout": "video:video:Main text:overlay:Text", # optional: stack as id:kind:name
        "created_ids": ["n1"]       # every id created, over all operations, in order
      },
      "reject": {"op_index": 0, "rule": "ripple_blocked", "field": null}   # ... or reject
    }

New ids come from a counter, "n1", "n2", ..., in the order the operations ask for them.
Notation strings are stored normalized (hyphens, single spaces) and compared exactly.
"""

import itertools
import json
import os
import re
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import pytest

from app.domain.document import AssetInfo, ProjectDocument
from app.domain.notation import format_timeline, format_track
from app.domain.types import AssetId
from app.operations import EditContext, OperationError, apply_operation

DEFAULT_DIR = Path(__file__).resolve().parents[3] / "cases" / "operations"


def cases_dir() -> Path:
    """`OPERATION_CASES_DIR` (docker-compose mounts the folder there), else the repo checkout."""
    path = Path(os.environ.get("OPERATION_CASES_DIR", DEFAULT_DIR))
    if not path.is_dir():
        pytest.fail(
            f"{path} not found: run from the repo checkout, or mount ./cases/operations and set "
            "OPERATION_CASES_DIR (docker-compose does this for the backend service)"
        )
    return path


@dataclass(frozen=True)
class OperationCase:
    file: str
    data: dict[str, Any]

    @property
    def id(self) -> str:
        return f"{self.file}: {self.data['id']}"


def load_cases() -> list[OperationCase]:
    cases: list[OperationCase] = []
    for path in sorted(cases_dir().glob("*.json")):
        for data in json.loads(path.read_text())["cases"]:
            cases.append(OperationCase(path.stem, data))
    return cases


def normalized(text: str) -> str:
    return re.sub(r"\s+", " ", text.replace("–", "-")).strip()


def build(case: OperationCase) -> tuple[ProjectDocument, EditContext]:
    doc = ProjectDocument.model_validate(case.data["document"])
    assets = {
        AssetId(asset_id): AssetInfo(id=AssetId(asset_id), **fields)
        for asset_id, fields in case.data["assets"].items()
    }
    numbers = itertools.count(1)
    return doc, EditContext(assets=assets, new_id=lambda: f"n{next(numbers)}")


def run_case(case: OperationCase) -> None:
    """Apply the case's operations and check `expect` or `reject`."""
    data = case.data
    assert ("expect" in data) != ("reject" in data), "a case has exactly one of expect/reject"
    doc, ctx = build(case)
    created: list[str] = []
    for index, op in enumerate(data["operations"]):
        try:
            result = apply_operation(doc, op["name"], op["params"], ctx)
        except OperationError as err:
            reject = data.get("reject")
            got = f"op {index} {op['name']}: rule={err.rule} field={err.field}: {err.message}"
            if reject is None:
                pytest.fail(f"unexpected rejection, {got}")
            assert (index, err.rule, err.field) == (
                reject["op_index"],
                reject["rule"],
                reject["field"],
            ), f"expected {reject}; got {got}"
            assert err.op == op["name"], got
            return
        doc = result.document
        created += result.created_ids
    if "reject" in data:
        pytest.fail(f"expected rejection {data['reject']} but every operation succeeded")
    _check_expect(doc, data["expect"], created)


def _check_expect(doc: ProjectDocument, expect: dict[str, Any], created: list[str]) -> None:
    for track_id, notation in expect.get("tracks", {}).items():
        assert notation == normalized(notation), f"stored notation not normalized: {notation!r}"
        track = doc.track(track_id)
        if track is None:
            pytest.fail(f"no track {track_id}\n\nfull timeline:\n{format_timeline(doc)}")
        actual = normalized(format_track(track))
        if actual != notation:
            pytest.fail(
                f"track {track_id} differs\n  expected: {notation}\n  actual:   {actual}"
                f"\n\nfull timeline:\n{format_timeline(doc)}"
            )
    if "layout" in expect:
        assert " ".join(f"{t.id}:{t.kind}:{t.name}" for t in doc.tracks) == expect["layout"]
    assert created == expect["created_ids"], "created ids differ"
    for track in doc.clip_tracks:
        for left, right in itertools.pairwise(track.clips):
            assert left.timeline_end_ms <= right.timeline_start_ms, (
                f"{left.id} overlaps {right.id}\n{format_timeline(doc)}"
            )
