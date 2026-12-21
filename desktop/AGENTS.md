# desktop/

## Purpose
The native macOS editor in C++20 and Qt 6 (design and decisions: [plans/12-desktop-migration.md](../plans/12-desktop-migration.md)). It replaces the web stack once it reaches parity; until then the Python backend is the reference.

## Contents
- `src/document/`: the project document and its JSON (plan 12, D10 step 2).
- `schemas/document.schema.json`: the JSON Schema generated from the C++ structs, committed so format changes show up in review.
- `tests/`: GoogleTest. `fixtures/` holds documents produced by the web app's Pydantic models.
- `CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`: the build. `triplets/arm64-osx-13.cmake` builds dependencies for macOS 13 on Apple Silicon.

## Build and test
Needs Command Line Tools with Apple clang 21 (the version tested; clang 14 can't compile reflect-cpp), CMake 3.25+, Ninja, and vcpkg. From this directory:

```
export VCPKG_ROOT=~/vcpkg
cmake --preset debug          # the first run also builds the dependencies
cmake --build --preset debug
ctest --preset debug
```

After an intended format change: `UPDATE_SNAPSHOTS=1 build/debug/document_tests`, then review the schema diff.

## How it fits in
Reads and writes the same document JSON as the web app, so web projects import as they are. The operations (step 3) will build on `src/document/` and run the shared cases in `cases/operations/`.

## Gotchas
- The core (document, operations, planner, agent) is plain C++: no Qt widgets or Apple headers.
- `vcpkg.json` must never enable FFmpeg's `gpl` or `nonfree` features (D2).
