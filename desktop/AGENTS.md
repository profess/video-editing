# desktop/

## Purpose
The native macOS editor in C++20 and Qt 6 (design and decisions: [plans/completed/12-desktop-migration.md](plans/completed/12-desktop-migration.md)). It replaces the web stack once it reaches parity; until then the Python backend is the reference.

## Contents
- `plans/`: [README.md](plans/README.md) indexes lifecycle, goldfish evidence and next actions; the desktop plans: `13-desktop-app.md` (the app: stages, class design, checklist), `15-long-videos.md` (an hour of footage, hundreds of clips), `10-editing-toolkit.md` and `capability-roadmap.md` (features after parity), `critiques/`, `results/`, `completed/` (`12-desktop-migration.md`: design decisions; `14-agent-perception.md`: what the agent knows about the footage; `15-simplify-code.md`: less code, clearer modules; `16-subfolders.md`: how `src/` is divided).
- `src/document/`: the project document and its JSON (plan 12, D10 step 2).
- `src/operations/`: every edit and read-only tool, registered by name (step 3).
- `src/footage/`: the footage index and its place on the timeline.
- `src/model/`: talking to a language model.
- `src/agent/`: the editing agent and its tools (step 4).
- `src/media/`: reading media files with FFmpeg's libraries.
- `src/analysis/`: makes the footage index: silences, transcript, shots, captions (step 5).
- `src/cli/`: `editor-cli`, the agent and analyzers as a command.
- `src/engine/`: playback: decoding, sound, drawing.
- `src/project/`: the open project and its file: history, media, saving (plan 13).
- `src/planner/`: what is on the screen and in the sound at each moment.
- `src/timeline/`: snapping and drags.
- `src/export/`: the MP4.
- `src/app/`: the app: window, agent panel, indexing, settings.
- `scripts/`: `make_playback_clips.sh` makes the test clips, `measure_playback.sh` runs the playback test on them, `package_app.sh` makes the disk image, `make_icon.sh` the icon.
- `packaging/`: `Info.plist` and icon of the app bundle.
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

The window needs Qt 6.10.3 (`uvx --from aqtinstall aqt install-qt mac desktop 6.10.3 clang_64 -O ~/Qt -m qtshadertools`; no Qt account or Xcode needed):

```
export QT_ROOT=~/Qt/6.10.3/macos
cmake --preset app-release
cmake --build --preset app-release
open build/app-release/editor.app
```

The preset `app` is a debug build with tests and with `EDITOR_DEV_ENV`: it reads the model key from the repo's `.env`. `app-release` doesn't; set a key in its Settings.

To give the app to someone: `scripts/package_app.sh` makes `build/package/<name>.dmg`, which needs no Qt. It is for the team only: it isn't notarized (D-018).

The first configure takes long, because it builds FFmpeg and whisper.cpp. libcurl comes with macOS.

GitHub runs the tests of the preset `app` on `main` and in pull requests ([desktop-tests.yml](../.github/workflows/desktop-tests.yml), D-020), but only if one of its `paths` has changed. **If the build or a test starts to read another folder outside `desktop/`, add it there.** The runner is slow: a test must not count on short waits being short. Tests run at the same time: give temporary files a name of their own (`getpid()`).

After an intended format change: `UPDATE_SNAPSHOTS=1 build/debug/document_tests`, then review the schema diff.

## Folders
Large folders of `src/` have subfolders by job (D-019): the top holds what other folders mostly use or what ties the parts together. Look for a part to split off when a folder grows past about 15 files. Includes name the whole path from `src/`. Subfolders have no `AGENTS.md`; the parent's lists their files.

## Style
Google style at 100 columns. When Claude Code edits a C++ file here, a hook ([.claude/hooks/cpp-lint.sh](../.claude/hooks/cpp-lint.sh), DECISIONS D-004) formats it and sends clang-tidy findings back to Claude. It needs `uv` and `jq`, and a configured `build/debug`. By hand, from this directory:

```
uvx clang-format@21.1.8 -i <files>
uvx clang-tidy@21.1.6 -p build/debug --quiet --extra-arg=-isysroot --extra-arg="$(xcrun --show-sdk-path)" <file.cpp>
```

## How it fits in
Reads and writes the same document JSON as the web app, so web projects import as they are. The operations build on `src/document/` and pass the shared cases in `cases/operations/`. The agent sends the model the same text as the web app, and `editor-cli` lets the web app's evaluations judge it. [Plan 13](plans/13-desktop-app.md) describes the app and what is still open.

## Gotchas
- The core (document, operations, footage, planner, model, agent) is plain C++: no Qt widgets or Apple headers.
- The table in `tests/layers_test.cpp` decides which folder of `src/` may include which. A new dependency needs a decision first (D-021).
- `vcpkg.json` must never enable FFmpeg's `gpl` or `nonfree` features (D2).
