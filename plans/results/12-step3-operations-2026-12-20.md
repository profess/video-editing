# Plan 12, step 3: operations in C++ (2026-12-20)

The Python backend is the reference. Each check compares the C++ operations with it.

| Check | Result |
|---|---|
| Shared cases, `cases/operations/*.json` | 143 of 143 pass (4 added here) |
| Agent tool schemas | equal to the web app's for all 16 tools |
| Read tools, param errors and conversions, invariants | 27 of 27 tests pass (includes the schema check) |
| Random edit sequences, generated and answered by the Python operations | 12000 of 12000 match |
| Document tests from step 2 | 58 of 58 pass |

The random sequences came from a throwaway script and are not committed.

## What the random sequences found

A first run of 6000 sequences found two problems, both fixed in the same change:

- **A bug in the reference.** Python's `remove_ranges` raised `InvariantViolation` ("shorter than one frame") 52 times. When two ranges almost touch, for example 38893-38909 and 38912-39412 ms, the 3 ms between them survived as a clip shorter than a frame. Both versions now merge ranges less than one frame apart (DECISIONS 065). The final run had no such error.
- **A different error field, twice.** When a call had a reversed range and a later bad param, C++ named the later one. Item rules now run in the same order as in Python (D-003).

The backend's unit tests also pass (386). Its integration tests were not run.
