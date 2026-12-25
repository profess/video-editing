# cases/

## Purpose
Shared test cases that more than one implementation must pass. They are the oracle, so they belong to no single implementation.

## Contents
- `operations/`: the operation case files (DECISIONS 064), one JSON file per family: `sync_lock.json` (S1-S22), `make_room.json` (R1-R16), `remove_ranges.json`, `operations.json` (clip and text operations: happy paths, the validation table, the one-frame minimum), `tracks.json`, `audio_tracks.json`. The format is documented in `backend/tests/support/cases.py`.
- `timeline/geometry.json`: snapping, ruler steps, scrubbing and drags; run by `geometry.test.ts` of the web timeline and by `desktop/tests/timeline_test.cpp`.

## How it fits in
The backend runs every file in `backend/tests/unit/test_operation_cases.py` (in Docker the folder is mounted at `/operation-cases` and found through `OPERATION_CASES_DIR`). The desktop app's C++ operations run the same files. The compositor's own case tables stay in `compositor/cases/`.

## Gotchas
- Notation strings are stored normalized (hyphens, single spaces); the runner fails on a string that isn't.
- New ids are `n1`, `n2`, ... in the order operations ask for them, and `created_ids` lists every one, so an implementation must create ids in the same order as the Python operations.
- `reject.field` is the dotted path the backend reports (`ranges.0.start_ms`), or `null`.
- Changing an expectation changes the contract for every implementation; change the Python behaviour and the file in the same commit.
