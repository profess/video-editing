# Plan 15 (simplify): results, 2026-12-25

All 15 steps of [15-simplify-code.md](../completed/15-simplify-code.md), on commit `52e727a`, one commit per step, in the order 1 to 10, 13, 14, 15, 11, 12. The code is that of the plan's trial, taken over step by step into the subfolders of [plan 16](../completed/16-subfolders.md).

## Size

C++ and QML in `desktop/src/`, in lines:

| | Lines |
|---|---|
| Before | 20,633 |
| After part 1 | 20,416 (-217) |
| After part 2 | 21,035 (+619) |

Part 1 saves less than the 245 in the plan for two reasons: 16 of those lines are in `CMakeLists.txt`, and `attempt` is a file of its own.

| Largest file | Before | After |
|---|---|---|
| `perception.cpp` | 505 | 15; the largest new file, `transcript_tools.cpp`, has 231 |
| `editor_session.cpp` | 536 | 315 |
| `project_file.cpp` | 360 | 275 |
| `agent_controller.cpp` | 342 | 312 |
| `agent_loop.cpp` | 333 | 128 |

## Checks

| Check | Result |
|---|---|
| Tests after every step, preset `app` | none failed: 526, and 527 from step 9 on. `Window.DrawsNewPicturesWhilePlaying` is skipped without a display |
| Tests at the end, preset `debug` (without Qt) | 478, none failed |
| Text sent to the model, after steps 2, 7, 8, 12, 13 and 14 | the same 4,181,761 bytes as before |
| Compiler warnings | none, as before |
| `qmllint` | the same 4 warnings |
| clang-tidy on the changed files | one unused `using`, removed |
| Layer check | fails when `planner/scene.hpp` includes the agent |
| Window tests with a real display | all 5 passed, also the two that failed in the plan's trial |

**Looked at,** in the pictures the window tests save: the settings, a project with clips and a text, the agent's proposal under review and after applying it. Same as before.

**Not tried by hand:** the three project dialogs, scrubbing, soloing a short track and locating a moved file. The tests cover soloing, locating, playing and stepping in the classes behind the window, not in the window itself.
