"""The shared operation case files in cases/operations/ (sync-lock S1-S22, make_room R1-R16,
remove_ranges, every operation's validation table, tracks, audio tracks). The same files are
the oracle for the desktop app's C++ operations (DECISIONS 064); the format is
described in tests/support/cases.py."""

import pytest

from tests.support.cases import OperationCase, load_cases, run_case

CASES = load_cases()


@pytest.mark.parametrize("case", CASES, ids=[c.id for c in CASES])
def test_operation_case(case: OperationCase) -> None:
    run_case(case)


def test_case_ids_are_unique_per_file() -> None:
    ids = [c.id for c in CASES]
    assert len(ids) == len(set(ids))
