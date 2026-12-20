"""Sync-lock ripple across tracks. The canonical cases S1-S22 are shared JSON in
cases/operations/sync_lock.json (run by test_operation_cases.py); this file keeps what the case
format can't express."""

from app.operations import apply_operation
from tests.support.assertions import assert_rejected
from tests.support.dsl import a, project, s


def test_ripple_blocked_names_the_track_and_clip() -> None:
    a1, a2, a3, b = a("a1", s(10)), a("a2", s(20)), a("a3", s(10)), a("b", s(30))
    doc, ctx = (
        project()
        .clip("c1", asset=a1)
        .clip("c2", asset=a2, src=(s(0), s(10)))
        .clip("c3", asset=a3)
        .video_track("v2")
        .clip("b1", asset=b, src=(s(0), s(3)), at=s(12))
        .build()
    )
    err = assert_rejected(
        lambda: apply_operation(doc, "delete_clip", {"clip_id": "c2", "ripple": True}, ctx),
        rule="ripple_blocked",
    )
    assert "'v2'" in err.message and "b1" in err.message and "remove_ranges" in err.message
