# desktop/

## Purpose
The native macOS editor in C++20 and Qt 6 (design and decisions: [plans/12-desktop-migration.md](../plans/12-desktop-migration.md)). It replaces the web stack once it reaches parity; until then the Python backend is the reference.

## Contents
- `src/document/`: the project document and its JSON (plan 12, D10 step 2).
- `src/operations/`: every edit and read-only tool, registered by name (step 3).
- `schemas/document.schema.json`: the JSON Schema generated from the C++ structs, committed so format changes show up in review.
- `tests/`: GoogleTest. `fixtures/` holds documents produced by the web app's Pydantic models.
- `.clang-format`, `.clang-tidy`: C++ style and lint rules (see [Style](#style)).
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

## Style
Google style at 100 columns. When Claude Code edits a C++ file here, a hook ([.claude/hooks/cpp-lint.sh](../.claude/hooks/cpp-lint.sh), DECISIONS D-004) formats it and sends clang-tidy findings back to Claude. It needs `uv` and `jq`, and a configured `build/debug`. By hand, from this directory:

```
uvx clang-format@21.1.8 -i <files>
uvx clang-tidy@21.1.6 -p build/debug --quiet --extra-arg=-isysroot --extra-arg="$(xcrun --show-sdk-path)" <file.cpp>
```

## How it fits in
Reads and writes the same document JSON as the web app, so web projects import as they are. The operations build on `src/document/` and pass the shared cases in `cases/operations/`. There is no UI, media engine or agent yet.

## Gotchas
- The core (document, operations, planner, agent) is plain C++: no Qt widgets or Apple headers.
- `vcpkg.json` must never enable FFmpeg's `gpl` or `nonfree` features (D2).
